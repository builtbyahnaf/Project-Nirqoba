#include "nirqoba/NVE/FfiTrust.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <sstream>

namespace nirq::nve::ffi {

namespace {

std::string to_lower_ascii(std::string_view input) {
  std::string out;
  out.reserve(input.size());
  for (char c : input) {
    out.push_back(static_cast<char>(
        std::tolower(static_cast<unsigned char>(c))));
  }
  return out;
}

bool is_unreserved_byte(unsigned char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
         (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' ||
         c == '~';
}

int hex_nibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

int source_precedence(NvePolicySource src) {
  switch (src) {
    case NvePolicySource::Default:
      return 0;
    case NvePolicySource::Manifest:
      return 1;
    case NvePolicySource::CommandLine:
      return 2;
  }
  return 0;
}

}  // namespace

const char* trust_level_name(TrustLevel level) {
  switch (level) {
    case TrustLevel::Unspecified:
      return "unspecified";
    case TrustLevel::Prohibited:
      return "prohibited";
    case TrustLevel::ExplicitlyTrusted:
      return "explicitly_trusted";
    case TrustLevel::RuntimeEnforced:
      return "runtime_enforced";
    case TrustLevel::ContractVerified:
      return "contract_verified";
    case TrustLevel::IndependentlyVerified:
      return "independently_verified";
  }
  return "unspecified";
}

bool parse_trust_level(std::string_view text, TrustLevel& out) {
  const std::string lower = to_lower_ascii(text);
  if (lower == "independently_verified" || lower == "independently-verified") {
    out = TrustLevel::IndependentlyVerified;
    return true;
  }
  if (lower == "contract_verified" || lower == "contract-verified") {
    out = TrustLevel::ContractVerified;
    return true;
  }
  if (lower == "runtime_enforced" || lower == "runtime-enforced") {
    out = TrustLevel::RuntimeEnforced;
    return true;
  }
  if (lower == "explicitly_trusted" || lower == "explicitly-trusted") {
    out = TrustLevel::ExplicitlyTrusted;
    return true;
  }
  if (lower == "prohibited") {
    out = TrustLevel::Prohibited;
    return true;
  }
  return false;
}

int trust_level_rank(TrustLevel level) {
  switch (level) {
    case TrustLevel::Unspecified:
      return -1;
    case TrustLevel::Prohibited:
      return 0;
    case TrustLevel::ExplicitlyTrusted:
      return 1;
    case TrustLevel::RuntimeEnforced:
      return 2;
    case TrustLevel::ContractVerified:
      return 3;
    case TrustLevel::IndependentlyVerified:
      return 4;
  }
  return -1;
}

bool trust_level_is_independent_verification(TrustLevel level) {
  return level == TrustLevel::IndependentlyVerified;
}

bool trust_level_is_verification_claim(TrustLevel level) {
  return level == TrustLevel::IndependentlyVerified ||
         level == TrustLevel::ContractVerified ||
         level == TrustLevel::RuntimeEnforced;
}

bool trust_level_requires_evidence(TrustLevel level) {
  return level == TrustLevel::IndependentlyVerified ||
         level == TrustLevel::ContractVerified ||
         level == TrustLevel::RuntimeEnforced;
}

bool can_transition_trust(TrustLevel from, TrustLevel to,
                          bool has_verified_evidence) {
  if (to == TrustLevel::Unspecified) return false;
  // Downgrading or prohibiting is always allowed.
  if (to == TrustLevel::Prohibited) return true;
  const int from_rank = trust_level_rank(from);
  const int to_rank = trust_level_rank(to);
  if (to_rank <= from_rank) {
    // Moving to a weaker or equal level requires evidence only if the target
    // level itself demands evidence.
    return !trust_level_requires_evidence(to) || has_verified_evidence;
  }
  // Promoting to a stronger trust level NEVER happens silently.
  if (trust_level_requires_evidence(to)) return has_verified_evidence;
  // ExplicitlyTrusted from Prohibited or Unspecified requires an explicit
  // project-owner decision, never silent promotion.
  return from == TrustLevel::Unspecified || from == TrustLevel::ExplicitlyTrusted;
}

const char* trust_policy_mode_name(TrustPolicyMode mode) {
  return mode == TrustPolicyMode::Strict ? "strict" : "advisory";
}

bool parse_trust_policy_mode(std::string_view text, TrustPolicyMode& out) {
  const std::string lower = to_lower_ascii(text);
  if (lower == "advisory") {
    out = TrustPolicyMode::Advisory;
    return true;
  }
  if (lower == "strict" || lower == "enforce") {
    out = TrustPolicyMode::Strict;
    return true;
  }
  return false;
}

TrustLevel TrustPolicy::resolve_dependency(std::string_view dep_id) const {
  TrustLevel best = TrustLevel::Unspecified;
  int best_prec = -1;
  for (const auto& ov : dependency_overrides) {
    if (ov.target != dep_id) continue;
    const int prec = source_precedence(ov.source);
    if (prec >= best_prec) {
      best_prec = prec;
      best = ov.level;
    }
  }
  return best;
}

TrustLevel TrustPolicy::resolve_symbol(std::string_view symbol) const {
  TrustLevel best = TrustLevel::Unspecified;
  int best_prec = -1;
  for (const auto& ov : symbol_overrides) {
    if (ov.target != symbol) continue;
    const int prec = source_precedence(ov.source);
    if (prec >= best_prec) {
      best_prec = prec;
      best = ov.level;
    }
  }
  return best;
}

bool parse_trust_policy_flag(std::string_view value, TrustPolicy& policy,
                             std::string& error) {
  TrustPolicyMode mode{};
  if (!parse_trust_policy_mode(value, mode)) {
    error = "invalid trust policy '" + std::string(value) +
            "'; expected advisory or strict";
    return false;
  }
  policy.mode = mode;
  policy.source = NvePolicySource::CommandLine;
  return true;
}

bool parse_trust_min_flag(std::string_view value, TrustPolicy& policy,
                          std::string& error) {
  TrustLevel level{};
  if (!parse_trust_level(value, level)) {
    error = "invalid minimum trust level '" + std::string(value) +
            "'; expected independently_verified, contract_verified, "
            "runtime_enforced, explicitly_trusted, or prohibited";
    return false;
  }
  policy.min_level = level;
  policy.min_level_source = NvePolicySource::CommandLine;
  return true;
}

std::string format_effect_mask(EffectMask mask) {
  if (mask == Effect::None) return "none";
  if (mask == Effect::All) return "all";
  std::vector<const char*> names;
  if (mask & Effect::Filesystem) names.push_back("filesystem");
  if (mask & Effect::Network) names.push_back("network");
  if (mask & Effect::Process) names.push_back("process");
  if (mask & Effect::Environment) names.push_back("environment");
  if (mask & Effect::Memory) names.push_back("memory");
  if (mask & Effect::Secret) names.push_back("secret");
  if (mask & Effect::Capability) names.push_back("capability");
  if (mask & Effect::GlobalState) names.push_back("global_state");
  if (mask & Effect::Io) names.push_back("io");
  std::string out;
  for (std::size_t i = 0; i < names.size(); ++i) {
    if (i > 0) out.push_back(',');
    out += names[i];
  }
  return out;
}

bool parse_effect_name(std::string_view name, EffectMask& bit) {
  const std::string lower = to_lower_ascii(name);
  if (lower == "none") {
    bit = Effect::None;
    return true;
  }
  if (lower == "all") {
    bit = Effect::All;
    return true;
  }
  if (lower == "filesystem" || lower == "fs") {
    bit = Effect::Filesystem;
    return true;
  }
  if (lower == "network" || lower == "net") {
    bit = Effect::Network;
    return true;
  }
  if (lower == "process" || lower == "proc") {
    bit = Effect::Process;
    return true;
  }
  if (lower == "environment" || lower == "env") {
    bit = Effect::Environment;
    return true;
  }
  if (lower == "memory" || lower == "mem") {
    bit = Effect::Memory;
    return true;
  }
  if (lower == "secret") {
    bit = Effect::Secret;
    return true;
  }
  if (lower == "capability" || lower == "cap") {
    bit = Effect::Capability;
    return true;
  }
  if (lower == "global_state" || lower == "global") {
    bit = Effect::GlobalState;
    return true;
  }
  if (lower == "io") {
    bit = Effect::Io;
    return true;
  }
  return false;
}

bool parse_effect_list(std::string_view csv, EffectMask& out) {
  out = Effect::None;
  if (csv.empty()) return true;
  std::size_t pos = 0;
  while (pos <= csv.size()) {
    const std::size_t comma = csv.find(',', pos);
    const std::size_t end = comma == std::string_view::npos ? csv.size() : comma;
    std::string_view token = csv.substr(pos, end - pos);
    while (!token.empty() &&
           std::isspace(static_cast<unsigned char>(token.front()))) {
      token.remove_prefix(1);
    }
    while (!token.empty() &&
           std::isspace(static_cast<unsigned char>(token.back()))) {
      token.remove_suffix(1);
    }
    if (token.empty()) return false;
    EffectMask bit = Effect::None;
    if (!parse_effect_name(token, bit)) return false;
    out |= bit;
    if (comma == std::string_view::npos) break;
    pos = comma + 1;
  }
  return true;
}

const char* ownership_mode_name(OwnershipMode mode) {
  switch (mode) {
    case OwnershipMode::Unknown:
      return "unknown";
    case OwnershipMode::Copy:
      return "copy";
    case OwnershipMode::Borrow:
      return "borrow";
    case OwnershipMode::BorrowMut:
      return "borrow_mut";
    case OwnershipMode::TransferIn:
      return "transfer_in";
    case OwnershipMode::TransferOut:
      return "transfer_out";
    case OwnershipMode::Retain:
      return "retain";
    case OwnershipMode::Release:
      return "release";
  }
  return "unknown";
}

bool parse_ownership_mode(std::string_view text, OwnershipMode& out) {
  const std::string lower = to_lower_ascii(text);
  if (lower == "unknown") out = OwnershipMode::Unknown;
  else if (lower == "copy") out = OwnershipMode::Copy;
  else if (lower == "borrow") out = OwnershipMode::Borrow;
  else if (lower == "borrow_mut") out = OwnershipMode::BorrowMut;
  else if (lower == "transfer_in") out = OwnershipMode::TransferIn;
  else if (lower == "transfer_out") out = OwnershipMode::TransferOut;
  else if (lower == "retain") out = OwnershipMode::Retain;
  else if (lower == "release") out = OwnershipMode::Release;
  else return false;
  return true;
}

const char* pointer_validity_name(PointerValidity validity) {
  switch (validity) {
    case PointerValidity::Unknown:
      return "unknown";
    case PointerValidity::NonNull:
      return "non_null";
    case PointerValidity::Nullable:
      return "nullable";
    case PointerValidity::ValidForRead:
      return "valid_read";
    case PointerValidity::ValidForWrite:
      return "valid_write";
    case PointerValidity::CallerAllocated:
      return "caller_alloc";
    case PointerValidity::CalleeAllocated:
      return "callee_alloc";
  }
  return "unknown";
}

bool parse_pointer_validity(std::string_view text, PointerValidity& out) {
  const std::string lower = to_lower_ascii(text);
  if (lower == "unknown") out = PointerValidity::Unknown;
  else if (lower == "non_null") out = PointerValidity::NonNull;
  else if (lower == "nullable") out = PointerValidity::Nullable;
  else if (lower == "valid_read") out = PointerValidity::ValidForRead;
  else if (lower == "valid_write") out = PointerValidity::ValidForWrite;
  else if (lower == "caller_alloc") out = PointerValidity::CallerAllocated;
  else if (lower == "callee_alloc") out = PointerValidity::CalleeAllocated;
  else return false;
  return true;
}

const char* alias_rule_name(AliasRule rule) {
  switch (rule) {
    case AliasRule::Unknown:
      return "unknown";
    case AliasRule::NoAlias:
      return "no_alias";
    case AliasRule::MayAlias:
      return "may_alias";
    case AliasRule::Shared:
      return "shared";
    case AliasRule::Exclusive:
      return "exclusive";
  }
  return "unknown";
}

bool parse_alias_rule(std::string_view text, AliasRule& out) {
  const std::string lower = to_lower_ascii(text);
  if (lower == "unknown") out = AliasRule::Unknown;
  else if (lower == "no_alias") out = AliasRule::NoAlias;
  else if (lower == "may_alias") out = AliasRule::MayAlias;
  else if (lower == "shared") out = AliasRule::Shared;
  else if (lower == "exclusive") out = AliasRule::Exclusive;
  else return false;
  return true;
}

const char* lifetime_rule_name(LifetimeRule rule) {
  switch (rule) {
    case LifetimeRule::Unknown:
      return "unknown";
    case LifetimeRule::CallDuration:
      return "call_duration";
    case LifetimeRule::Static:
      return "static";
    case LifetimeRule::OwnedByCallee:
      return "owned_by_callee";
    case LifetimeRule::OwnedByCaller:
      return "owned_by_caller";
    case LifetimeRule::BorrowedFromArg:
      return "borrowed_from_arg";
  }
  return "unknown";
}

bool parse_lifetime_rule(std::string_view text, LifetimeRule& out) {
  const std::string lower = to_lower_ascii(text);
  if (lower == "unknown") out = LifetimeRule::Unknown;
  else if (lower == "call_duration") out = LifetimeRule::CallDuration;
  else if (lower == "static") out = LifetimeRule::Static;
  else if (lower == "owned_by_callee") out = LifetimeRule::OwnedByCallee;
  else if (lower == "owned_by_caller") out = LifetimeRule::OwnedByCaller;
  else if (lower == "borrowed_from_arg") out = LifetimeRule::BorrowedFromArg;
  else return false;
  return true;
}

const char* release_rule_name(ReleaseRule rule) {
  switch (rule) {
    case ReleaseRule::Unknown:
      return "unknown";
    case ReleaseRule::None:
      return "none";
    case ReleaseRule::CallerReleases:
      return "caller_releases";
    case ReleaseRule::CalleeReleases:
      return "callee_releases";
    case ReleaseRule::AllocatorSpecific:
      return "allocator_specific";
  }
  return "unknown";
}

bool parse_release_rule(std::string_view text, ReleaseRule& out) {
  const std::string lower = to_lower_ascii(text);
  if (lower == "unknown") out = ReleaseRule::Unknown;
  else if (lower == "none") out = ReleaseRule::None;
  else if (lower == "caller_releases") out = ReleaseRule::CallerReleases;
  else if (lower == "callee_releases") out = ReleaseRule::CalleeReleases;
  else if (lower == "allocator_specific") out = ReleaseRule::AllocatorSpecific;
  else return false;
  return true;
}

AbiTargetSpec AbiTargetSpec::host_default() {
  AbiTargetSpec spec;
#if defined(_WIN32)
  spec.triple = "x86_64-pc-windows-msvc";
  spec.arch = "x86_64";
  spec.os = "windows";
  spec.pointer_size = 8;
  spec.pointer_align = 8;
  spec.little_endian = true;
  spec.default_cc = CallingConvention::Win64;
#elif defined(__aarch64__)
  spec.triple = "aarch64-unknown-linux-gnu";
  spec.arch = "aarch64";
  spec.os = "linux";
  spec.pointer_size = 8;
  spec.pointer_align = 8;
  spec.little_endian = true;
  spec.default_cc = CallingConvention::Default;
#else
  spec.triple = "x86_64-unknown-linux-gnu";
  spec.arch = "x86_64";
  spec.os = "linux";
  spec.pointer_size = 8;
  spec.pointer_align = 8;
  spec.little_endian = true;
  spec.default_cc = CallingConvention::SysV64;
#endif
  return spec;
}

bool calling_convention_compatible(CallingConvention cc,
                                   const AbiTargetSpec& target) {
  if (cc == CallingConvention::Default) return true;
  if (target.arch == "x86_64") {
    if (target.os == "windows") {
      return cc == CallingConvention::Win64 || cc == CallingConvention::Cdecl ||
             cc == CallingConvention::StdCall ||
             cc == CallingConvention::FastCall ||
             cc == CallingConvention::VectorCall ||
             cc == CallingConvention::SysV64;
    }
    if (target.os == "linux" || target.os == "macos") {
      return cc == CallingConvention::SysV64 || cc == CallingConvention::Cdecl ||
             cc == CallingConvention::Win64;
    }
  }
  if (target.arch == "aarch64") {
    return cc == CallingConvention::Cdecl || cc == CallingConvention::Default;
  }
  return false;
}

std::string percent_encode_canonical(std::string_view input) {
  static constexpr char kHex[] = "0123456789ABCDEF";
  std::string out;
  out.reserve(input.size());
  for (unsigned char c : input) {
    if (is_unreserved_byte(c)) {
      out.push_back(static_cast<char>(c));
    } else {
      out.push_back('%');
      out.push_back(kHex[(c >> 4) & 0x0F]);
      out.push_back(kHex[c & 0x0F]);
    }
  }
  return out;
}

bool percent_decode_canonical(std::string_view input, std::string& out) {
  out.clear();
  out.reserve(input.size());
  for (std::size_t i = 0; i < input.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(input[i]);
    if (c == '%') {
      if (i + 2 >= input.size()) return false;
      const int hi = hex_nibble(input[i + 1]);
      const int lo = hex_nibble(input[i + 2]);
      if (hi < 0 || lo < 0) return false;
      const unsigned char decoded = static_cast<unsigned char>((hi << 4) | lo);
      // Reject non-canonical encoding of unreserved bytes.
      if (is_unreserved_byte(decoded)) return false;
      out.push_back(static_cast<char>(decoded));
      i += 2;
    } else if (is_unreserved_byte(c)) {
      out.push_back(static_cast<char>(c));
    } else {
      return false;
    }
  }
  return true;
}

bool is_lower_hex_sha256(std::string_view text) {
  if (text.size() != 64) return false;
  for (char c : text) {
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
  }
  return true;
}

}  // namespace nirq::nve::ffi
