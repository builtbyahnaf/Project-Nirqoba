; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) local_unnamed_addr #0

; Function Attrs: mustprogress nounwind willreturn
declare void @nrq_gc_root_unregister(ptr captures(none)) local_unnamed_addr #1

; Function Attrs: nounwind
define noundef i64 @main() local_unnamed_addr #2 {
vector.ph:
  %0 = alloca [64 x i64], align 16
  %1 = getelementptr inbounds nuw i8, ptr %0, i64 64
  %2 = getelementptr inbounds nuw i8, ptr %0, i64 128
  %3 = getelementptr inbounds nuw i8, ptr %0, i64 192
  store <8 x i64> <i64 0, i64 2, i64 4, i64 6, i64 8, i64 10, i64 12, i64 14>, ptr %0, align 16
  store <8 x i64> <i64 16, i64 18, i64 20, i64 22, i64 24, i64 26, i64 28, i64 30>, ptr %1, align 16
  store <8 x i64> <i64 32, i64 34, i64 36, i64 38, i64 40, i64 42, i64 44, i64 46>, ptr %2, align 16
  store <8 x i64> <i64 48, i64 50, i64 52, i64 54, i64 56, i64 58, i64 60, i64 62>, ptr %3, align 16
  %4 = getelementptr inbounds nuw i8, ptr %0, i64 256
  %5 = getelementptr inbounds nuw i8, ptr %0, i64 320
  %6 = getelementptr inbounds nuw i8, ptr %0, i64 384
  %7 = getelementptr inbounds nuw i8, ptr %0, i64 448
  store <8 x i64> <i64 64, i64 66, i64 68, i64 70, i64 72, i64 74, i64 76, i64 78>, ptr %4, align 16
  store <8 x i64> <i64 80, i64 82, i64 84, i64 86, i64 88, i64 90, i64 92, i64 94>, ptr %5, align 16
  store <8 x i64> <i64 96, i64 98, i64 100, i64 102, i64 104, i64 106, i64 108, i64 110>, ptr %6, align 16
  store <8 x i64> <i64 112, i64 114, i64 116, i64 118, i64 120, i64 122, i64 124, i64 126>, ptr %7, align 16
  %8 = getelementptr inbounds nuw i8, ptr %0, i64 64
  %9 = getelementptr inbounds nuw i8, ptr %0, i64 128
  %10 = getelementptr inbounds nuw i8, ptr %0, i64 192
  %wide.load = load <8 x i64>, ptr %0, align 16
  %wide.load38 = load <8 x i64>, ptr %8, align 16
  %wide.load39 = load <8 x i64>, ptr %9, align 16
  %wide.load40 = load <8 x i64>, ptr %10, align 16
  %11 = getelementptr inbounds nuw i8, ptr %0, i64 256
  %12 = getelementptr inbounds nuw i8, ptr %0, i64 320
  %13 = getelementptr inbounds nuw i8, ptr %0, i64 384
  %14 = getelementptr inbounds nuw i8, ptr %0, i64 448
  %wide.load.1 = load <8 x i64>, ptr %11, align 16
  %wide.load38.1 = load <8 x i64>, ptr %12, align 16
  %wide.load39.1 = load <8 x i64>, ptr %13, align 16
  %wide.load40.1 = load <8 x i64>, ptr %14, align 16
  %15 = add <8 x i64> %wide.load.1, %wide.load
  %16 = add <8 x i64> %wide.load38.1, %wide.load38
  %17 = add <8 x i64> %wide.load39.1, %wide.load39
  %18 = add <8 x i64> %wide.load40.1, %wide.load40
  %bin.rdx = add <8 x i64> %16, %15
  %bin.rdx43 = add <8 x i64> %17, %bin.rdx
  %bin.rdx44 = add <8 x i64> %18, %bin.rdx43
  %19 = tail call i64 @llvm.vector.reduce.add.v8i64(<8 x i64> %bin.rdx44)
  %20 = tail call i32 @nrq_print_int(i64 %19)
  call void @nrq_gc_root_unregister(ptr nonnull %0)
  ret i64 0
}

; Function Attrs: nocallback nocreateundeforpoison nofree nosync nounwind speculatable willreturn memory(none)
declare i64 @llvm.vector.reduce.add.v8i64(<8 x i64>) #3

attributes #0 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { mustprogress nounwind willreturn }
attributes #2 = { nounwind }
attributes #3 = { nocallback nocreateundeforpoison nofree nosync nounwind speculatable willreturn memory(none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
