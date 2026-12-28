// NVE Phase 12 — Deterministic, versioned dependency verification metadata.
//
// Binds exact dependency identity, version, content integrity (SHA-256 + size),
// contract version, ABI assumptions, exported contract digests, transitive
// dependency pins, and verification evidence.
//
// Non-proof evidence kinds (`checksum`, `signature`, `registry_claim`) NEVER
// satisfy `independently_verified` and always record `verified_by_kernel=false`.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "nirqoba/NVE/FfiTrust.h"

namespace nirq::nve::ffi {

inline constexpr const char* kDependencyMetadataFormatVersion =
    "NVE-DEP-META-V1";

enum class EvidenceKind {
  ProofBundle,
  TvBundle,
  ContractCheck,
  RuntimeHarness,
  Checksum,
  Signature,
  RegistryClaim,
};

const char* evidence_kind_name(EvidenceKind kind);
bool parse_evidence_kind(std::string_view text, EvidenceKind& out);

// True only for independent kernel-checkable proof/TV evidence. Always false
// for checksums, signatures, registry claims, and author assertions.
bool evidence_kind_can_establish_independent_verification(EvidenceKind kind);

struct DependencyContractRef {
  std::string symbol;
  std::string contract_version;
  std::string contract_sha256;

  bool operator<(const DependencyContractRef& other) const {
    return symbol < other.symbol;
  }
};

struct DependencyEvidenceRef {
  EvidenceKind kind = EvidenceKind::Checksum;
  std::string digest_sha256;
  std::string verifier_version;
  bool verified_by_kernel = false;
};

struct TransitiveDependencyPin {
  std::string dependency_id;
  std::string version;
  std::string content_sha256;

  bool operator<(const TransitiveDependencyPin& other) const {
    return dependency_id < other.dependency_id;
  }
};

struct DependencyMetadata {
  std::string format_version = kDependencyMetadataFormatVersion;
  std::string dependency_id;
  std::string version;
  std::string content_sha256;
  std::uint64_t content_size = 0;
  std::string contract_version = "1.0.0";
  std::string abi_triple;
  std::uint32_t pointer_size = 8;
  CallingConvention calling_convention = CallingConvention::Default;
  TrustLevel requested_trust_level = TrustLevel::Unspecified;
  std::vector<DependencyContractRef> exported_contracts;
  std::vector<DependencyEvidenceRef> evidence;
  std::vector<TransitiveDependencyPin> transitive_dependencies;
  std::string integrity_sha256;

  // Deterministic SHA-256 digest of the canonical metadata body (excluding
  // integrity_sha256).
  std::string body_sha256() const;
  bool has_independent_evidence() const;
  bool has_contract_evidence() const;
  bool has_runtime_evidence() const;
};

enum class DependencyStatus {
  Valid,
  Missing,
  Malformed,
  IntegrityMismatch,
  StaleVersion,
  AbiMismatch,
  TransitiveChanged,
  InsufficientEvidence,
  EscalationAttempt,
  Prohibited,
};

const char* dependency_status_name(DependencyStatus status);

struct DependencyValidationResult {
  bool valid = false;
  DependencyStatus status = DependencyStatus::Missing;
  // The strongest trust level actually supported by evidence and policy.
  // Never silently promoted above what evidence justifies.
  TrustLevel effective_trust_level = TrustLevel::Unspecified;
  std::vector<std::string> reasons;
};

// Serializes `meta` to canonical LF-terminated `NVE-DEP-META-V1` text with a
// computed `integrity_sha256` footer. Entries are sorted canonically.
std::string serialize_dependency_metadata(const DependencyMetadata& meta);

// Strictly parses canonical `NVE-DEP-META-V1` text. Rejects CR/NUL, missing
// trailing LF, non-canonical percent-encoding, unsorted or duplicate contract
// or transitive entries, invalid digests, wrong counts, and mismatched
// integrity footers.
bool parse_dependency_metadata(std::string_view text, DependencyMetadata& out,
                               std::string& error);

// Verifies `meta` against expected identity, version, content hash/size,
// target ABI, requested trust level, and policy. Enforces non-escalation and
// refuses to equate checksum/signature/registry claims with verification.
DependencyValidationResult verify_dependency_metadata(
    const DependencyMetadata& meta, const AbiTargetSpec& target,
    const std::string& expected_id, const std::string& expected_version,
    const std::string& expected_content_sha256,
    std::uint64_t expected_content_size, const TrustPolicy& policy);

// Computes all directly or transitively invalidated dependency ids when moving
// from `previous` to `current`. Any content, version, contract, ABI, or
// transitive pin change invalidates the dependency and every dependent that
// pins it.
std::vector<std::string> compute_invalidation_set(
    const std::map<std::string, DependencyMetadata>& previous,
    const std::map<std::string, DependencyMetadata>& current);

}  // namespace nirq::nve::ffi
