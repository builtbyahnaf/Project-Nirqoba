#pragma once

#include <string>
#include <string_view>

#include "nirqoba/NVE/TVEvidence.h"

namespace nirq::nve::tv {

// Canonical NVE-TRANSFORM-V1 bundle serializer and hardened parser.
//
// Arbitrary strings use canonical percent-encoding: bytes in [A-Za-z0-9_.-]
// are literal; every other byte is %XX with uppercase hex digits. The footer
// integrity_sha256 covers the exact canonical body bytes preceding it.
//
// SECURITY NOTE: Integrity is unkeyed SHA-256 and detects corruption/tampering
// only; it is not a signature. Deserialization returning Status::Proven means
// only that the bundle is syntactically valid and its footer matches. Callers
// MUST run TVChecker to validate artifacts and preservation checks.
std::string percent_encode(std::string_view value);
bool percent_decode_canonical(std::string_view encoded, std::string& out,
                              std::string& error);
bool is_sha256_hex(std::string_view value);

std::string spec_sha256(std::string_view spec_record_bytes);

// Emits a canonical bundle body without the integrity footer.
std::string serialize_bundle_body(const TVBundle& bundle);

// Serializes the bundle canonically and appends the integrity footer.
std::string serialize_bundle(const TVBundle& bundle);

// Parses and integrity-checks a canonical NVE-TRANSFORM-V1 bundle.
// Returns ResourceLimit if input exceeds limits.max_bundle_bytes or a count
// exceeds its limit; InvalidCertificate for any malformed/noncanonical input,
// bad footer, unknown names, or a required-check list that differs from the
// fixed mandatory list for the declared transformation.
Status deserialize_bundle(std::string_view input, TVBundle& out,
                          const TVLimits& limits, std::string& error);

}  // namespace nirq::nve::tv
