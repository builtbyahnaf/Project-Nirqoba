#pragma once

#include <string>
#include <string_view>

namespace nirq::nve::proof {

// NOTE: Cryptographic integrity (SHA-256) detects accidental corruption and
// tampering of serialized proof artifacts. It NEVER establishes mathematical
// proof validity — validity is established solely by the independent proof
// kernel checking every inference step.

// Computes the FIPS 180-4 SHA-256 digest of `input` and returns 64 lowercase
// hexadecimal characters.
std::string sha256_hex(std::string_view input);

// Compares two strings in constant time with respect to their contents to
// avoid timing side channels during digest verification.
bool constant_time_equal(std::string_view a, std::string_view b);

} // namespace nirq::nve::proof
