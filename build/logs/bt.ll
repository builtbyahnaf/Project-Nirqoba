define internal fastcc ptr @build_tree(i64 %0, i64 %1) unnamed_addr #8 {
  %3 = alloca { ptr, i64, [1 x ptr] }, align 8
  %4 = getelementptr inbounds nuw i8, ptr %3, i64 8
  store i64 1, ptr %4, align 8
  %5 = getelementptr inbounds nuw i8, ptr %3, i64 16
  store ptr null, ptr %5, align 8
  %6 = tail call align 64 ptr @llvm.threadlocal.address.p0(ptr @nrq_gc_fast_tls)
  %7 = getelementptr i8, ptr %6, i64 16
  %8 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  %9 = and i64 %8, 9
  %10 = icmp eq i64 %9, 0
  br i1 %10, label %11, label %122, !prof !7

11:                                               ; preds = %2
  %12 = load ptr, ptr %7, align 16
  store ptr %12, ptr %3, align 8
  store atomic ptr %3, ptr %7 release, align 16
  br label %13

13:                                               ; preds = %11, %122
  %14 = phi i64 [ %123, %122 ], [ 0, %11 ]
  %15 = phi i64 [ %124, %122 ], [ %8, %11 ]
  %16 = phi ptr [ null, %122 ], [ %12, %11 ]
  %17 = load atomic i32, ptr @nrq_alloc_site_id_0 acquire, align 4
  %18 = icmp ne i32 %17, 0
  %19 = and i64 %15, 4294967263
  %20 = icmp eq i64 %19, 0
  %21 = and i1 %20, %18
  br i1 %21, label %22, label %116, !prof !7

22:                                               ; preds = %13
  %23 = getelementptr i8, ptr %6, i64 8
  %24 = load ptr, ptr %6, align 64
  %25 = load ptr, ptr %23, align 8
  %26 = ptrtoint ptr %24 to i64
  %27 = ptrtoint ptr %25 to i64
  %28 = add i64 %26, 32
  %.not = icmp ugt i64 %28, %27
  br i1 %.not, label %.thread, label %30, !prof !8

.thread:                                          ; preds = %22
  %29 = call ptr @nrq_gc_allocate_array_planned(ptr nonnull %5, i64 1, i64 24, ptr nonnull @nrq_gc_layout_0_8, i64 2, ptr nonnull @nrq_alloc_site_0, i32 515)
  br label %119

30:                                               ; preds = %22
  %31 = getelementptr i8, ptr %24, i64 32
  store ptr %31, ptr %6, align 64
  %32 = zext i32 %17 to i64
  %33 = call i64 @llvm.fshl.i64(i64 %32, i64 %15, i64 32)
  store i64 %33, ptr %24, align 8
  %34 = getelementptr i8, ptr %24, i64 8
  %35 = getelementptr i8, ptr %6, i64 32
  %36 = load i64, ptr %35, align 32
  %37 = add i64 %36, 24
  store i64 %37, ptr %35, align 32
  %38 = getelementptr i8, ptr %6, i64 40
  %39 = load i64, ptr %38, align 8
  %40 = add i64 %39, 1
  store i64 %40, ptr %38, align 8
  store ptr %34, ptr %5, align 8
  br label %41

41:                                               ; preds = %30, %119
  %42 = phi ptr [ %120, %119 ], [ %34, %30 ]
  %43 = phi i64 [ %121, %119 ], [ %15, %30 ]
  %44 = and i64 %43, 1
  %45 = icmp eq i64 %44, 0
  br i1 %45, label %46, label %50, !prof !7

46:                                               ; preds = %41
  store ptr %42, ptr %5, align 8
  br label %47

47:                                               ; preds = %46, %50
  %48 = getelementptr i8, ptr %42, i64 16
  store i64 %1, ptr %48, align 8
  %49 = icmp sgt i64 %0, 0
  br i1 %49, label %52, label %87

50:                                               ; preds = %41
  call void @nrq_gc_root_store(ptr nonnull %5, ptr %42)
  %51 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  br label %47

52:                                               ; preds = %47
  %53 = add nsw i64 %0, -1
  %54 = shl i64 %1, 1
  %55 = call fastcc ptr @build_tree(i64 %53, i64 %54)
  %56 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  %57 = and i64 %56, 1
  %58 = icmp eq i64 %57, 0
  %59 = getelementptr i8, ptr %6, i64 24
  %60 = load ptr, ptr %59, align 8
  %61 = icmp eq ptr %60, %55
  %62 = and i1 %58, %61
  br i1 %62, label %63, label %105, !prof !7

63:                                               ; preds = %52
  store ptr null, ptr %59, align 8
  br label %64

64:                                               ; preds = %63, %105
  %65 = phi i64 [ %106, %105 ], [ %56, %63 ]
  %66 = load ptr, ptr %5, align 8
  %67 = and i64 %65, 33
  %68 = icmp eq i64 %67, 0
  br i1 %68, label %69, label %107, !prof !7

69:                                               ; preds = %64
  store ptr %55, ptr %66, align 8
  br label %70

70:                                               ; preds = %69, %107
  %71 = or disjoint i64 %54, 1
  %72 = call fastcc ptr @build_tree(i64 %53, i64 %71)
  %73 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  %74 = and i64 %73, 1
  %75 = icmp eq i64 %74, 0
  %76 = load ptr, ptr %59, align 8
  %77 = icmp eq ptr %76, %72
  %78 = and i1 %75, %77
  br i1 %78, label %79, label %109, !prof !7

79:                                               ; preds = %70
  store ptr null, ptr %59, align 8
  br label %80

80:                                               ; preds = %79, %109
  %81 = phi i64 [ %110, %109 ], [ %73, %79 ]
  %82 = load ptr, ptr %5, align 8
  %83 = getelementptr i8, ptr %82, i64 8
  %84 = and i64 %81, 33
  %85 = icmp eq i64 %84, 0
  br i1 %85, label %86, label %111, !prof !7

86:                                               ; preds = %80
  store ptr %72, ptr %83, align 8
  br label %87

87:                                               ; preds = %111, %86, %47
  %88 = load ptr, ptr %5, align 8
  %89 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  %90 = and i64 %89, 1
  %91 = icmp eq i64 %90, 0
  %92 = getelementptr i8, ptr %6, i64 64
  %93 = load ptr, ptr %92, align 64
  %94 = icmp ne ptr %93, null
  %95 = getelementptr i8, ptr %6, i64 24
  %96 = load ptr, ptr %95, align 8
  %97 = icmp eq ptr %96, null
  %98 = and i1 %91, %94
  %99 = and i1 %98, %97
  br i1 %99, label %100, label %113, !prof !7

100:                                              ; preds = %87
  store ptr %88, ptr %95, align 8
  br label %101

101:                                              ; preds = %100, %113
  %102 = icmp eq i64 %14, 0
  br i1 %102, label %103, label %125, !prof !7

103:                                              ; preds = %101
  store atomic ptr %16, ptr %7 release, align 16
  br label %104

104:                                              ; preds = %103, %125
  ret ptr %88

105:                                              ; preds = %52
  call void @nrq_gc_unpin(ptr %55)
  %106 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  br label %64

107:                                              ; preds = %64
  call void @nrq_gc_root_store(ptr %66, ptr %55)
  %108 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  br label %70

109:                                              ; preds = %70
  call void @nrq_gc_unpin(ptr %72)
  %110 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  br label %80

111:                                              ; preds = %80
  call void @nrq_gc_root_store(ptr %83, ptr %72)
  %112 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  br label %87

113:                                              ; preds = %87
  %114 = call ptr @nrq_gc_pin_transfer(ptr %88)
  %115 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  br label %101

116:                                              ; preds = %13
  %117 = call ptr @nrq_gc_allocate_array_planned(ptr nonnull %5, i64 1, i64 24, ptr nonnull @nrq_gc_layout_0_8, i64 2, ptr nonnull @nrq_alloc_site_0, i32 515)
  %118 = icmp eq i32 %17, 0
  br i1 %118, label %codeRepl, label %119

codeRepl:                                         ; preds = %116
  call fastcc void @build_tree.cold.1() #14
  br label %119

119:                                              ; preds = %.thread, %codeRepl, %116
  %120 = phi ptr [ %29, %.thread ], [ %117, %codeRepl ], [ %117, %116 ]
  %121 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  br label %41

122:                                              ; preds = %2
  %123 = tail call i64 @nrq_gc_root_frame_begin()
  call void @nrq_gc_root_register_typed(ptr nonnull %5, i64 8, ptr nonnull @nrq_gc_layout_0, i64 1)
  %124 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  br label %13

125:                                              ; preds = %101
  call void @nrq_gc_root_frame_end(i64 %14)
  br label %104
}
