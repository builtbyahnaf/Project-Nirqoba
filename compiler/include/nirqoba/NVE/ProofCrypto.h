#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace nirq::nve::proof {

// NOTE: Cryptographic integrity (SHA-256) detects accidental corruption and
// tampering of serialized proof artifacts. It NEVER establishes mathematical
// proof validity — validity is established solely by the independent proof
// kernel checking every inference step.

// Incremental FIPS 180-4 SHA-256. Used by binary/file digesting so large
// artifacts never need to be loaded into memory at once. The digest is
// finalized once; subsequent update/hex_digest calls return false/empty.
class Sha256 {
 public:
  Sha256();

  void update(const void* data, std::size_t length);
  void update(std::string_view text) { update(text.data(), text.size()); }

  // Finalizes and returns 64 lowercase hexadecimal characters. Calling more
  // than once returns an empty string.
  std::string hex_digest();

 private:
  void compress(const unsigned char* block);

  std::array<std::uint32_t, 8> state_;
  std::array<unsigned char, 64> buffer_;
  std::size_t buffer_len_ = 0;
  std::uint64_t total_bytes_ = 0;
  bool finalized_ = false;
};

// Computes the FIPS 180-4 SHA-256 digest of `input` and returns 64 lowercase
// hexadecimal characters.
std::string sha256_hex(std::string_view input);

// Compares two strings in constant time with respect to their contents to
// avoid timing side channels during digest verification.
bool constant_time_equal(std::string_view a, std::string_view b);

} // namespace nirq::nve::proof
