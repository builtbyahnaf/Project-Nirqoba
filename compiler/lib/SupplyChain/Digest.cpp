#include "nirqoba/SupplyChain/Digest.h"

#include <atomic>
#include <cstdio>
#include <fstream>
#include <system_error>

#include "nirqoba/NVE/ProofCrypto.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace nirq::supplychain {
namespace {

namespace fs = std::filesystem;

std::atomic<std::uint64_t> g_temp_counter{0};

std::uint64_t process_id() {
#ifdef _WIN32
  return static_cast<std::uint64_t>(GetCurrentProcessId());
#else
  return static_cast<std::uint64_t>(getpid());
#endif
}

}  // namespace

bool digest_bytes(std::string_view bytes, FileDigest& out) {
  nirq::nve::proof::Sha256 hasher;
  hasher.update(bytes);
  out.sha256 = hasher.hex_digest();
  out.size_bytes = static_cast<std::uint64_t>(bytes.size());
  return out.sha256.size() == 64;
}

bool is_plain_regular_file(const std::filesystem::path& path) {
  std::error_code ec;
  const fs::file_status link_status = fs::symlink_status(path, ec);
  if (ec || !fs::is_regular_file(link_status)) return false;
#ifdef _WIN32
  const DWORD attributes = GetFileAttributesW(path.wstring().c_str());
  if (attributes == INVALID_FILE_ATTRIBUTES) return false;
  if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) return false;
#endif
  return true;
}

bool digest_file(const std::filesystem::path& path, FileDigest& out,
                 std::string& error) {
  out = FileDigest{};
  if (!is_plain_regular_file(path)) {
    error = "not a plain regular file: '" + path.generic_string() + "'";
    return false;
  }
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    error = "cannot open '" + path.generic_string() + "' for digesting";
    return false;
  }
  nirq::nve::proof::Sha256 hasher;
  char buffer[65536];
  std::uint64_t total = 0;
  while (input) {
    input.read(buffer, sizeof(buffer));
    const std::streamsize got = input.gcount();
    if (got > 0) {
      hasher.update(buffer, static_cast<std::size_t>(got));
      total += static_cast<std::uint64_t>(got);
    }
  }
  if (!input.eof()) {
    error = "read failed while digesting '" + path.generic_string() + "'";
    return false;
  }
  out.sha256 = hasher.hex_digest();
  out.size_bytes = total;
  return out.sha256.size() == 64;
}

bool read_bounded_file(const std::filesystem::path& path,
                       std::size_t max_bytes, std::string& out,
                       std::string& error) {
  out.clear();
  if (!is_plain_regular_file(path)) {
    error = "not a plain regular file: '" + path.generic_string() + "'";
    return false;
  }
  std::error_code size_ec;
  const std::uintmax_t file_size = fs::file_size(path, size_ec);
  if (size_ec) {
    error = "cannot determine size of '" + path.generic_string() + "'";
    return false;
  }
  if (file_size > static_cast<std::uintmax_t>(max_bytes)) {
    error = "file exceeds the length limit: '" + path.generic_string() + "'";
    return false;
  }
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    error = "cannot open '" + path.generic_string() + "'";
    return false;
  }
  out.resize(static_cast<std::size_t>(file_size));
  if (!out.empty()) {
    input.read(out.data(), static_cast<std::streamsize>(out.size()));
    if (input.gcount() != static_cast<std::streamsize>(out.size())) {
      out.clear();
      error = "short read from '" + path.generic_string() + "'";
      return false;
    }
  }
  return true;
}

bool write_file_atomic(const std::filesystem::path& path,
                       std::string_view content, std::string& error) {
  if (path.empty()) {
    error = "empty output path";
    return false;
  }
  const std::uint64_t counter = g_temp_counter.fetch_add(1);
  const fs::path staged = path.parent_path() /
                          (path.filename().string() + "." +
                           std::to_string(process_id()) + "." +
                           std::to_string(counter) + ".tmp");
  {
    std::ofstream output(staged, std::ios::binary | std::ios::trunc);
    if (!output) {
      error = "cannot create staging file for '" + path.generic_string() + "'";
      return false;
    }
    if (!content.empty()) {
      output.write(content.data(), static_cast<std::streamsize>(content.size()));
    }
    output.flush();
    if (!output) {
      output.close();
      std::error_code remove_ec;
      fs::remove(staged, remove_ec);
      error = "cannot write staging file for '" + path.generic_string() + "'";
      return false;
    }
  }
#ifdef _WIN32
  if (!MoveFileExW(staged.wstring().c_str(), path.wstring().c_str(),
                   MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    const DWORD code = GetLastError();
    std::error_code remove_ec;
    fs::remove(staged, remove_ec);
    error = "cannot atomically replace '" + path.generic_string() +
            "' (system error " + std::to_string(static_cast<unsigned long>(code)) +
            ")";
    return false;
  }
#else
  if (std::rename(staged.c_str(), path.c_str()) != 0) {
    std::error_code remove_ec;
    fs::remove(staged, remove_ec);
    error = "cannot atomically replace '" + path.generic_string() + "'";
    return false;
  }
#endif
  return true;
}

}  // namespace nirq::supplychain
