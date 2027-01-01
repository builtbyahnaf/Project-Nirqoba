// Supply-chain digest and bounded file helpers (S6, 1.262-beta).
//
// Digests establish integrity of bytes, not authenticity or safety. Files are
// streamed in fixed-size chunks so arbitrarily large artifacts are hashed with
// bounded memory. Symbolic links and reparse points are rejected for digest
// input so a path cannot silently redirect a hash to another file.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace nirq::supplychain {

struct FileDigest {
  std::string sha256;
  std::uint64_t size_bytes = 0;
};

bool digest_bytes(std::string_view bytes, FileDigest& out);
bool digest_file(const std::filesystem::path& path, FileDigest& out,
                 std::string& error);

// Reads a regular file into memory, refusing anything larger than max_bytes.
bool read_bounded_file(const std::filesystem::path& path, std::size_t max_bytes,
                       std::string& out, std::string& error);

// Writes content through a sibling temporary file and atomically replaces the
// final path on success. On failure the final path is left untouched.
bool write_file_atomic(const std::filesystem::path& path,
                       std::string_view content, std::string& error);

// Creates the path exclusively (failing if it already exists, and never
// following symbolic links or reparse points) and writes content to it. For
// fresh staging names chosen by the caller.
bool write_file_exclusive(const std::filesystem::path& path,
                          std::string_view content, std::string& error);

// Returns true when the path names a regular file that is not a symbolic link
// or reparse point.
bool is_plain_regular_file(const std::filesystem::path& path);

}  // namespace nirq::supplychain
