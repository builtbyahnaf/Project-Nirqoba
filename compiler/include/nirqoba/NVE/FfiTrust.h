// NVE Phase 12 — FFI, Dependencies & Ecosystem Trust vocabulary and policy.
//
// Defines the five project-selectable trust classifications, external effect
// flags, ABI target specification, ownership/pointer/alias/lifetime/release
// rules, and trust policy precedence (CLI > manifest > default).
//
// This header belongs to the standalone `nirqoba_dep_trust_kernel` library and
// has no dependency on LLVM, MLIR, or compiler internals.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "nirqoba/Common/CallingConvention.h"
#include "nirqoba/NVE/Policy.h"

namespace nirq::nve::ffi {

// Five explicit project-selectable trust levels, plus Unspecified for
// unconfigured boundaries (which are always treated conservatively as
// untrusted).
enum class TrustLevel {
  Unspecified = 0,
  Prohibited = 1,
  ExplicitlyTrusted = 2,
  RuntimeEnforced = 3,
  ContractVerified = 4,
  IndependentlyVerified = 5,
};

const char* trust_level_name(TrustLevel level);
bool parse_trust_level(std::string_view text, TrustLevel& out);
int trust_level_rank(TrustLevel level);

// True only for IndependentlyVerified (verified by an independent proof or
// translation-validation kernel). Never true for ExplicitlyTrusted or
// Prohibited.
bool trust_level_is_independent_verification(TrustLevel level);

// True when the level claims some form of checking (IndependentlyVerified,
// ContractVerified, or RuntimeEnforced). ExplicitlyTrusted is a project risk
// acceptance decision and MUST NOT be reported as verification.
bool trust_level_is_verification_claim(TrustLevel level);

// True when entering the level requires machine-checkable evidence.
bool trust_level_requires_evidence(TrustLevel level);

// Returns true iff transitioning from `from` to `to` is allowed given whether
// the target level's evidence requirements have been independently satisfied.
// Never silently promotes a dependency or boundary to a stronger trust level.
bool can_transition_trust(TrustLevel from, TrustLevel to,
                          bool has_verified_evidence);

// Trust policy mode: Advisory preserves NVE's default warning model for
// unverified boundaries; Strict rejects prohibited or insufficiently trusted
// boundaries with NRQ3069.
enum class TrustPolicyMode {
  Advisory,
  Strict,
};

const char* trust_policy_mode_name(TrustPolicyMode mode);
bool parse_trust_policy_mode(std::string_view text, TrustPolicyMode& out);

struct TrustOverride {
  std::string target;  // dependency id or external symbol name
  TrustLevel level = TrustLevel::Unspecified;
  NvePolicySource source = NvePolicySource::Manifest;
  std::string justification;
};

struct TrustPolicy {
  TrustPolicyMode mode = TrustPolicyMode::Advisory;
  NvePolicySource source = NvePolicySource::Default;
  TrustLevel min_level = TrustLevel::ExplicitlyTrusted;
  NvePolicySource min_level_source = NvePolicySource::Default;
  std::vector<std::string> metadata_paths;
  std::vector<TrustOverride> dependency_overrides;
  std::vector<TrustOverride> symbol_overrides;

  // Resolves the configured trust level for a dependency or symbol, respecting
  // CLI > manifest > default precedence. Returns Unspecified if no override
  // applies.
  TrustLevel resolve_dependency(std::string_view dep_id) const;
  TrustLevel resolve_symbol(std::string_view symbol) const;
};

// Parses `--nve-trust-policy=<advisory|strict>`.
bool parse_trust_policy_flag(std::string_view value, TrustPolicy& policy,
                             std::string& error);

// Parses `--nve-trust-min=<level>`.
bool parse_trust_min_flag(std::string_view value, TrustPolicy& policy,
                          std::string& error);

// Explicit external effect declarations.
using EffectMask = std::uint32_t;

namespace Effect {
constexpr EffectMask None = 0u;
constexpr EffectMask Filesystem = 1u << 0;
constexpr EffectMask Network = 1u << 1;
constexpr EffectMask Process = 1u << 2;
constexpr EffectMask Environment = 1u << 3;
constexpr EffectMask Memory = 1u << 4;
constexpr EffectMask Secret = 1u << 5;
constexpr EffectMask Capability = 1u << 6;
constexpr EffectMask GlobalState = 1u << 7;
constexpr EffectMask Io = 1u << 8;
constexpr EffectMask All = (1u << 9) - 1u;
}  // namespace Effect

std::string format_effect_mask(EffectMask mask);
bool parse_effect_name(std::string_view name, EffectMask& bit);
bool parse_effect_list(std::string_view csv, EffectMask& out);

// Pointer and ownership contract vocabularies.
enum class OwnershipMode {
  Unknown = 0,
  Copy,
  Borrow,
  BorrowMut,
  TransferIn,
  TransferOut,
  Retain,
  Release,
};

enum class PointerValidity {
  Unknown = 0,
  NonNull,
  Nullable,
  ValidForRead,
  ValidForWrite,
  CallerAllocated,
  CalleeAllocated,
};

enum class AliasRule {
  Unknown = 0,
  NoAlias,
  MayAlias,
  Shared,
  Exclusive,
};

enum class LifetimeRule {
  Unknown = 0,
  CallDuration,
  Static,
  OwnedByCallee,
  OwnedByCaller,
  BorrowedFromArg,
};

enum class ReleaseRule {
  Unknown = 0,
  None,
  CallerReleases,
  CalleeReleases,
  AllocatorSpecific,
};

const char* ownership_mode_name(OwnershipMode mode);
bool parse_ownership_mode(std::string_view text, OwnershipMode& out);

const char* pointer_validity_name(PointerValidity validity);
bool parse_pointer_validity(std::string_view text, PointerValidity& out);

const char* alias_rule_name(AliasRule rule);
bool parse_alias_rule(std::string_view text, AliasRule& out);

const char* lifetime_rule_name(LifetimeRule rule);
bool parse_lifetime_rule(std::string_view text, LifetimeRule& out);

const char* release_rule_name(ReleaseRule rule);
bool parse_release_rule(std::string_view text, ReleaseRule& out);

// Target ABI specification for compatibility checks.
struct AbiTargetSpec {
  std::string triple = "x86_64-pc-windows-msvc";
  std::string arch = "x86_64";
  std::string os = "windows";
  std::uint32_t pointer_size = 8;
  std::uint32_t pointer_align = 8;
  bool little_endian = true;
  CallingConvention default_cc = CallingConvention::Win64;

  static AbiTargetSpec host_default();
};

// Returns true when the calling convention is supported on `target`.
bool calling_convention_compatible(CallingConvention cc,
                                   const AbiTargetSpec& target);

// Canonical uppercase percent-encoding helpers shared by FFI contracts and
// dependency metadata (matching the Phase 9/10 canonical text convention).
std::string percent_encode_canonical(std::string_view input);
bool percent_decode_canonical(std::string_view input, std::string& out);
bool is_lower_hex_sha256(std::string_view text);

}  // namespace nirq::nve::ffi
