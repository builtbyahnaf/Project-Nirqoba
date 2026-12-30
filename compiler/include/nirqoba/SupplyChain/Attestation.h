// Build attestation record (NIRQOBA-ATTESTATION-V1, S6, 1.262-beta).
//
// An attestation binds one artifact digest and size to the exact canonical
// provenance document that describes its build. It does not assert that the
// artifact is safe, only that these bytes and this provenance record are the
// pair the producer attested. Authenticity requires a separate signature.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "nirqoba/SupplyChain/BuildProvenance.h"
#include "nirqoba/SupplyChain/Digest.h"

namespace nirq::supplychain {

inline constexpr std::string_view kAttestationHeader = "NIRQOBA-ATTESTATION-V1";

struct Attestation {
  std::string format_version = "1";
  std::string artifact_name;
  std::string artifact_sha256;
  std::uint64_t artifact_size = 0;
  std::string provenance_sha256;
  std::uint64_t provenance_size = 0;
  std::string tool_name = "nirqoba";
  std::string tool_version;
  std::string reproducibility = "not-verified";

  bool to_text(std::string& out, std::string& error) const;
  static bool parse(std::string_view text, Attestation& out,
                    std::string& error);
  bool content_digest(FileDigest& out, std::string& error) const;
};

// Produces an attestation for a parsed provenance record and its exact
// canonical text. Fails closed when the provenance is malformed or does not
// describe the supplied artifact digest.
bool create_attestation(const BuildProvenance& provenance,
                        std::string_view provenance_text,
                        const std::string& artifact_name,
                        const FileDigest& artifact_digest,
                        Attestation& out, std::string& error);

// Verifies that the attestation matches the artifact digest, the provenance
// text (parsed and re-hashed) and the embedded provenance artifact binding.
bool verify_attestation(const Attestation& attestation,
                        std::string_view provenance_text,
                        const FileDigest& artifact_digest,
                        std::string& error);

}  // namespace nirq::supplychain
