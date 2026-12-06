#pragma once

namespace nirq {

// Calling convention attached to an `extern` declaration and its call sites.
// Default maps to the platform C ABI (`ccc` in LLVM IR). Explicit annotations
// (`__stdcall`, `__cdecl`, `__fastcall`, `__win64`, `__sysv64`, `__vectorcall`,
// or the corresponding `extern "<abi>"` strings) lower directly to MLIR/LLVM
// calling conventions on both the external declaration and every call op.
enum class CallingConvention {
  Default,
  Cdecl,
  StdCall,
  FastCall,
  Win64,
  SysV64,
  VectorCall,
};

inline const char* calling_convention_name(CallingConvention cc) {
  switch (cc) {
    case CallingConvention::Default:
      return "C";
    case CallingConvention::Cdecl:
      return "__cdecl";
    case CallingConvention::StdCall:
      return "__stdcall";
    case CallingConvention::FastCall:
      return "__fastcall";
    case CallingConvention::Win64:
      return "__win64";
    case CallingConvention::SysV64:
      return "__sysv64";
    case CallingConvention::VectorCall:
      return "__vectorcall";
  }
  return "C";
}

}  // namespace nirq
