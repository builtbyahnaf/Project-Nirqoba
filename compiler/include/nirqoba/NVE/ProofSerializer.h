#pragma once

#include "nirqoba/NVE/ProofIR.h"

#include <cstddef>
#include <string>
#include <string_view>

namespace nirq::nve::proof {

inline constexpr std::string_view kProofFormatVersion = "NVE-PROOF-V1";

// Deterministic canonical serializer and hardened parser for NVE proof
// propositions, obligations, certificates, and standalone bundles.
//
// Format version: NVE-PROOF-V1.
// Arbitrary strings are unambiguously percent-encoded (every byte outside
// [A-Za-z0-9_.-] is emitted as %XX with uppercase hex digits).
//
// SECURITY NOTE: Deserialization and SHA-256 integrity verification only
// establish syntactic well-formedness and detect corruption or tampering.
// A ProofStatus::Proven return value from deserialize_certificate() or
// deserialize_bundle() does NOT mean the proof is mathematically valid —
// callers MUST still run the independent ProofChecker kernel on the parsed
// obligation and certificate to establish soundness.

std::string serialize_proposition(const Proposition& prop);

bool deserialize_proposition(std::string_view input,
                             Proposition& out,
                             std::size_t max_depth,
                             std::string& error);

std::string serialize_obligation(const ProofObligation& obligation);

bool deserialize_obligation(std::string_view input,
                            ProofObligation& out,
                            const CheckerLimits& limits,
                            std::string& error);

// Serializes the certificate in canonical NVE-PROOF-V1 form and computes and
// appends the integrity_sha256 footer over the exact canonical body bytes
// preceding the checksum line.
std::string serialize_certificate(const ProofCertificate& cert);

// Parses and integrity-checks a canonical NVE-PROOF-V1 proof certificate.
//
// Returns:
//   - ProofStatus::Proven on valid syntax and matching integrity_sha256 footer.
//     (Caller MUST still verify mathematical validity using ProofChecker!)
//   - ProofStatus::ResourceLimit if input.size() > limits.max_cert_bytes or
//     if proposition depth, step count, or dependency count exceeds limits.
//   - ProofStatus::InvalidCertificate on any malformed syntax, unknown version,
//     duplicate step ID, missing or mismatched SHA-256 footer, integer
//     overflow, invalid hex/percent encoding, trailing garbage, or unknown
//     proposition/rule kind.
ProofStatus deserialize_certificate(std::string_view input,
                                    ProofCertificate& out,
                                    const CheckerLimits& limits,
                                    std::string& error);

// Convenience bundle format pairing a ProofObligation and ProofCertificate
// for standalone `nirqoba-proof-check verify <file.nveproof>`.
std::string serialize_bundle(const ProofObligation& obligation,
                             const ProofCertificate& cert);

// Parses a standalone bundle and verifies the certificate's SHA-256 footer.
// Returns ProofStatus::Proven only when both parse cleanly and the integrity
// footer matches; caller MUST still run ProofChecker for mathematical validity.
ProofStatus deserialize_bundle(std::string_view input,
                               ProofObligation& ob,
                               ProofCertificate& cert,
                               const CheckerLimits& limits,
                               std::string& error);

} // namespace nirq::nve::proof
