// NVE Phase 12 — Explicit, versioned foreign-function contracts and ABI /
// ownership validation.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "nirqoba/NVE/FfiTrust.h"

namespace nirq::nve::ffi {

inline constexpr const char* kFfiContractFormatVersion = "NVE-FFI-CONTRACT-V1";

struct FfiParamContract {
  std::size_t index = 0;
  std::string name;
  std::string type_desc;
  std::uint64_t size_bytes = 0;
  std::uint32_t align_bytes = 0;
  OwnershipMode ownership = OwnershipMode::Unknown;
  PointerValidity pointer_validity = PointerValidity::Unknown;
  AliasRule alias_rule = AliasRule::Unknown;
  LifetimeRule lifetime_rule = LifetimeRule::Unknown;
  ReleaseRule release_rule = ReleaseRule::Unknown;
  bool is_pointer = false;
  bool is_mutable = false;
  bool is_out_param = false;
  bool retains_pointer = false;
  bool accepts_secret = false;
  bool requires_trusted = false;
  std::int64_t lifetime_arg_index = -1;
};

struct FfiReturnContract {
  std::string type_desc = "void";
  std::uint64_t size_bytes = 0;
  std::uint32_t align_bytes = 0;
  OwnershipMode ownership = OwnershipMode::Unknown;
  PointerValidity pointer_validity = PointerValidity::Unknown;
  ReleaseRule release_rule = ReleaseRule::Unknown;
  bool is_pointer = false;
  bool tainted_return = true;
  bool secret_return = false;
  std::int64_t lifetime_arg_index = -1;
};

struct FfiCallbackContract {
  std::size_t param_index = 0;
  CallingConvention calling_convention = CallingConvention::Default;
  EffectMask effects = Effect::All;
  bool retains_callback = true;
  bool may_reenter = true;
  bool conservative_provenance = true;
};

struct FfiContract {
  std::string format_version = kFfiContractFormatVersion;
  std::string contract_version = "1.0.0";
  std::string symbol;
  std::string dependency_name;
  std::string abi = "C";
  CallingConvention calling_convention = CallingConvention::Default;
  std::string platform_constraint;  // empty = any, or "windows"/"linux"/"x86_64-pc-windows-msvc"
  bool variadic = false;
  std::size_t fixed_param_count = 0;
  EffectMask effects = Effect::None;
  std::vector<std::string> capabilities_required;
  std::vector<FfiParamContract> params;
  FfiReturnContract return_contract;
  std::vector<FfiCallbackContract> callbacks;
  TrustLevel declared_trust_level = TrustLevel::Unspecified;
  std::string evidence_sha256;
  std::string integrity_sha256;

  // True when all ABI, layout, ownership, and effect fields are explicitly
  // specified (no Unknown ownership/validity/release on pointer params).
  bool is_complete() const;
  // Deterministic SHA-256 digest of the canonical contract body (excluding
  // integrity_sha256).
  std::string content_sha256() const;
};

enum class ContractIssueKind {
  MissingContract,
  MalformedContract,
  VersionMismatch,
  CallingConventionMismatch,
  PlatformMismatch,
  ParamCountMismatch,
  VariadicMismatch,
  LayoutSizeMismatch,
  AlignmentMismatch,
  PointerValidityConflict,
  OwnershipTransferConflict,
  DoubleReleaseRisk,
  AliasingConflict,
  LifetimeHazard,
  MutabilityConflict,
  RetainedPointerHazard,
  CallbackHazard,
};

const char* contract_issue_kind_name(ContractIssueKind kind);

struct ContractIssue {
  ContractIssueKind kind = ContractIssueKind::MalformedContract;
  std::int64_t param_index = -1;
  std::string message;
  std::string remediation;
};

struct ContractValidationResult {
  bool ok = true;
  std::vector<ContractIssue> issues;

  void add_issue(ContractIssueKind kind, std::int64_t param_index,
                 std::string message, std::string remediation);
};

// Serializes `contract` to canonical LF-terminated `NVE-FFI-CONTRACT-V1` text
// with a computed `integrity_sha256` footer.
std::string serialize_ffi_contract(const FfiContract& contract);

// Parses canonical `NVE-FFI-CONTRACT-V1` text strictly, rejecting CR/NUL,
// non-canonical percent-encoding, missing fields, wrong counts, or bad
// integrity footers.
bool parse_ffi_contract(std::string_view text, FfiContract& out,
                        std::string& error);

// Validates ABI compatibility (calling convention, platform constraints,
// variadic consistency, fixed param count, layout size and power-of-two
// alignment) against `target`.
ContractValidationResult validate_abi_compatibility(
    const FfiContract& contract, const AbiTargetSpec& target,
    std::size_t actual_param_count, bool actual_variadic,
    CallingConvention actual_cc);

// Validates ownership transfer, pointer validity, double-release risks,
// aliasing contradictions, mutability, retained pointer lifetimes, and callback
// hazards.
ContractValidationResult validate_ownership_contract(
    const FfiContract& contract);

// Runs both ABI and ownership validation.
ContractValidationResult validate_ffi_contract(
    const FfiContract& contract, const AbiTargetSpec& target,
    std::size_t actual_param_count, bool actual_variadic,
    CallingConvention actual_cc);

// Parses a calling convention string ("C", "__cdecl", "__stdcall", "__fastcall",
// "__win64", "__sysv64", "__vectorcall").
bool parse_calling_convention(std::string_view text, CallingConvention& out);

}  // namespace nirq::nve::ffi
