// Source locations for every diagnostic and typed-IR operation.
//
// A location is recorded against one owned source file. `line` and `column` are
// 1-based and derived from `offset` by SourceFile; `length` is the number of
// bytes the span covers so diagnostics can underline the whole token.
#pragma once

#include <cstddef>
#include <string>

namespace nirq {

struct SourceLocation {
  std::string file;
  std::size_t offset = 0;
  std::size_t line = 1;
  std::size_t column = 1;
  std::size_t length = 0;

  bool is_valid() const { return !file.empty(); }

  // "file:line:column", the form used at the start of every rendered diagnostic.
  std::string to_string() const {
    return file + ":" + std::to_string(line) + ":" + std::to_string(column);
  }
};

// Converts `path` into a portable, forward-slash relocatable path suitable for
// debug TIR output, MLIR FileLineColLoc emission, and Rust-style debug
// diagnostics. When `path` lies under `base_dir` (defaulting to the current
// working directory), returns its relative path; otherwise strips drive and
// host root prefixes so debug output stays relocatable across machines.
std::string relocatable_source_path(const std::string& path,
                                    const std::string& base_dir = {});

}  // namespace nirq
