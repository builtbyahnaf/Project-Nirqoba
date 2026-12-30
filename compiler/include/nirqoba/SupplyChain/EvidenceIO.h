// Bounded loading of supply-chain evidence documents (S6, 1.262-beta).
//
// Every reader has an explicit byte bound and rejects symbolic links and
// reparse points through read_bounded_file. Error strings carry file paths and
// format reasons only; they never include file contents (in particular, never
// HMAC key bytes). Parsing delegates to the canonical document parsers, so a
// tampered footer, unknown field or non-canonical encoding fails closed.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "nirqoba/SupplyChain/Attestation.h"
#include "nirqoba/SupplyChain/BuildProvenance.h"
#include "nirqoba/SupplyChain/Lockfile.h"
#include "nirqoba/SupplyChain/Policy.h"
#include "nirqoba/SupplyChain/RollbackState.h"
#include "nirqoba/SupplyChain/Signature.h"

namespace nirq::supplychain {

inline constexpr std::size_t kMaxPolicyDocumentBytes = 64u * 1024u;
inline constexpr std::size_t kMaxTrustStoreBytes = 1024u * 1024u;
inline constexpr std::size_t kMaxSignatureDocumentBytes = 16u * 1024u;
inline constexpr std::size_t kMaxProvenanceDocumentBytes = 4u * 1024u * 1024u;
inline constexpr std::size_t kMaxAttestationDocumentBytes = 64u * 1024u;
inline constexpr std::size_t kMaxLockfileDocumentBytes = 16u * 1024u * 1024u;
inline constexpr std::size_t kMaxRollbackDocumentBytes = 8u * 1024u;
inline constexpr std::size_t kMinHmacKeyBytes = 16u;
inline constexpr std::size_t kMaxHmacKeyBytes = 64u;

bool load_policy_document(const std::filesystem::path& path,
                          SupplyChainPolicy& out, std::string& error);
bool load_trust_store_document(const std::filesystem::path& path,
                               TrustStore& out, std::string& error);
bool load_signature_document(const std::filesystem::path& path,
                             SignatureEnvelope& out, std::string& error);
// Reads raw HMAC key bytes from a regular file of 16..64 bytes. The key bytes
// are never included in an error message.
bool load_hmac_key_document(const std::filesystem::path& path,
                            std::vector<std::uint8_t>& out,
                            std::string& error);
// Parses a provenance document and returns the exact bytes read, which are the
// payload a signature envelope authenticates.
bool load_provenance_document(const std::filesystem::path& path,
                              BuildProvenance& out, std::string& raw_text,
                              std::string& error);
// Parses an attestation document and returns the exact bytes read.
bool load_attestation_document(const std::filesystem::path& path,
                               Attestation& out, std::string& raw_text,
                               std::string& error);
bool load_lockfile_document(const std::filesystem::path& path, Lockfile& out,
                            std::string& error);
bool load_rollback_document(const std::filesystem::path& path,
                            RollbackState& out, std::string& error);

}  // namespace nirq::supplychain
