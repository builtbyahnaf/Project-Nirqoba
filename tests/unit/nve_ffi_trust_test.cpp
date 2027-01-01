// NVE Phase 12 (1.226-beta) FFI, dependency verification metadata, and
// ecosystem trust unit tests.
#include "test_harness.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "nirqoba/Diagnostics/Diagnostic.h"
#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Frontend/Ast.h"
#include "nirqoba/Frontend/Lexer.h"
#include "nirqoba/Frontend/Parser.h"
#include "nirqoba/Frontend/SourceFile.h"
#include "nirqoba/NVE/DependencyMetadata.h"
#include "nirqoba/NVE/FfiContract.h"
#include "nirqoba/NVE/FfiTrust.h"
#include "nirqoba/NVE/FfiTrustVerifier.h"
#include "nirqoba/NVE/ProofCrypto.h"
#include "nirqoba/Sema/TypeChecker.h"

using namespace nirq;
using namespace nirq::nve;
using namespace nirq::nve::ffi;

namespace {

std::unique_ptr<Program> parse_source(const std::string& code,
                                      DiagnosticEngine& diag) {
  SourceFile source("nve_ffi_trust_unit.nrqba", code);
  Lexer lexer(source, diag);
  Parser parser(lexer.tokenize(), diag);
  return parser.parse_program();
}

FfiContract make_complete_contract(const std::string& sym = "ext_hash") {
  FfiContract c;
  c.contract_version = "1.0.0";
  c.symbol = sym;
  c.dependency_name = "crypto_ext";
  c.abi = "C";
  c.calling_convention = CallingConvention::Default;
  c.platform_constraint = "";
  c.effects = Effect::Memory | Effect::Secret;
  c.capabilities_required = {"mem.read"};

  FfiParamContract p0;
  p0.index = 0;
  p0.name = "buf";
  p0.type_desc = "ptr<byte>";
  p0.size_bytes = 8;
  p0.align_bytes = 8;
  p0.is_pointer = true;
  p0.ownership = OwnershipMode::Borrow;
  p0.pointer_validity = PointerValidity::ValidForRead;
  p0.alias_rule = AliasRule::Shared;
  p0.lifetime_rule = LifetimeRule::CallDuration;
  p0.release_rule = ReleaseRule::None;
  p0.accepts_secret = true;
  c.params.push_back(p0);

  c.return_contract.type_desc = "int";
  c.return_contract.size_bytes = 8;
  c.return_contract.align_bytes = 8;
  c.return_contract.is_pointer = false;
  c.return_contract.tainted_return = false;
  return c;
}

DependencyMetadata make_dep_meta(const std::string& id = "crypto_ext",
                                 const std::string& version = "1.2.0",
                                 const std::string& payload = "abc") {
  DependencyMetadata m;
  m.dependency_id = id;
  m.version = version;
  m.content_sha256 = proof::sha256_hex(payload);
  m.content_size = payload.size();
  m.contract_version = "1.0.0";
  m.abi_triple = AbiTargetSpec::host_default().triple;
  m.pointer_size = AbiTargetSpec::host_default().pointer_size;
  m.calling_convention = CallingConvention::Default;
  m.requested_trust_level = TrustLevel::ContractVerified;
  DependencyEvidenceRef ev;
  ev.kind = EvidenceKind::ContractCheck;
  ev.digest_sha256 = proof::sha256_hex("contract-check-" + id);
  ev.verifier_version = "1.226-beta";
  ev.verified_by_kernel = false;
  m.evidence.push_back(ev);
  return m;
}

bool has_diag_code(const DiagnosticEngine& diag, const std::string& code) {
  for (const auto& d : diag.diagnostics()) {
    if (d.code == code) return true;
  }
  return false;
}

}  // namespace

// ---------------------------------------------------------------------------
// 1. Trust level vocabulary & policy precedence
// ---------------------------------------------------------------------------

TEST(NveFfiTrust, AdvisoryCatalogEntries) {
  const auto* d_ffi = find_warning_descriptor(diag::kSecurityAdvisoryFfiBoundary);
  ASSERT_TRUE(d_ffi != nullptr);
  EXPECT_EQ(d_ffi->level, WarningLevel::High);

  const auto* d_dep = find_warning_descriptor(diag::kSecurityAdvisoryDependencyTrust);
  ASSERT_TRUE(d_dep != nullptr);
  EXPECT_EQ(d_dep->level, WarningLevel::High);
}

TEST(NveFfiTrust, FiveTrustLevelsDistinctSemantics) {
  TrustLevel lvl{};
  EXPECT_TRUE(parse_trust_level("independently_verified", lvl));
  EXPECT_EQ(lvl, TrustLevel::IndependentlyVerified);
  EXPECT_TRUE(trust_level_is_independent_verification(lvl));
  EXPECT_TRUE(trust_level_is_verification_claim(lvl));
  EXPECT_TRUE(trust_level_requires_evidence(lvl));

  EXPECT_TRUE(parse_trust_level("contract_verified", lvl));
  EXPECT_EQ(lvl, TrustLevel::ContractVerified);
  EXPECT_FALSE(trust_level_is_independent_verification(lvl));
  EXPECT_TRUE(trust_level_is_verification_claim(lvl));
  EXPECT_TRUE(trust_level_requires_evidence(lvl));

  EXPECT_TRUE(parse_trust_level("runtime_enforced", lvl));
  EXPECT_EQ(lvl, TrustLevel::RuntimeEnforced);
  EXPECT_FALSE(trust_level_is_independent_verification(lvl));
  EXPECT_TRUE(trust_level_is_verification_claim(lvl));
  EXPECT_TRUE(trust_level_requires_evidence(lvl));

  EXPECT_TRUE(parse_trust_level("explicitly_trusted", lvl));
  EXPECT_EQ(lvl, TrustLevel::ExplicitlyTrusted);
  EXPECT_FALSE(trust_level_is_independent_verification(lvl));
  EXPECT_FALSE(trust_level_is_verification_claim(lvl));
  EXPECT_FALSE(trust_level_requires_evidence(lvl));

  EXPECT_TRUE(parse_trust_level("prohibited", lvl));
  EXPECT_EQ(lvl, TrustLevel::Prohibited);
  EXPECT_FALSE(trust_level_is_independent_verification(lvl));
  EXPECT_FALSE(trust_level_is_verification_claim(lvl));
  EXPECT_FALSE(trust_level_requires_evidence(lvl));
}

TEST(NveFfiTrust, NonEscalationTransitions) {
  // Cannot promote without evidence.
  EXPECT_FALSE(can_transition_trust(TrustLevel::ExplicitlyTrusted,
                                    TrustLevel::ContractVerified, false));
  EXPECT_FALSE(can_transition_trust(TrustLevel::ContractVerified,
                                    TrustLevel::IndependentlyVerified, false));
  EXPECT_FALSE(can_transition_trust(TrustLevel::Unspecified,
                                    TrustLevel::RuntimeEnforced, false));
  // Allowed with verified evidence.
  EXPECT_TRUE(can_transition_trust(TrustLevel::ExplicitlyTrusted,
                                   TrustLevel::ContractVerified, true));
  EXPECT_TRUE(can_transition_trust(TrustLevel::ContractVerified,
                                   TrustLevel::IndependentlyVerified, true));
  // Downgrade / prohibition always allowed.
  EXPECT_TRUE(can_transition_trust(TrustLevel::IndependentlyVerified,
                                   TrustLevel::Prohibited, false));
  EXPECT_TRUE(can_transition_trust(TrustLevel::ContractVerified,
                                   TrustLevel::ExplicitlyTrusted, false));
}

TEST(NveFfiTrust, PolicyPrecedenceCliOverManifest) {
  TrustPolicy policy;
  policy.dependency_overrides.push_back(
      {"libfoo", TrustLevel::Prohibited, NvePolicySource::Manifest, ""});
  EXPECT_EQ(policy.resolve_dependency("libfoo"), TrustLevel::Prohibited);

  policy.dependency_overrides.push_back(
      {"libfoo", TrustLevel::ExplicitlyTrusted, NvePolicySource::CommandLine, ""});
  EXPECT_EQ(policy.resolve_dependency("libfoo"), TrustLevel::ExplicitlyTrusted);

  std::string err;
  EXPECT_TRUE(parse_trust_policy_flag("strict", policy, err));
  EXPECT_EQ(policy.mode, TrustPolicyMode::Strict);
  EXPECT_EQ(policy.source, NvePolicySource::CommandLine);
  EXPECT_FALSE(parse_trust_policy_flag("bogus", policy, err));
}

TEST(NveFfiTrust, EffectMaskRoundTrip) {
  EffectMask mask = Effect::None;
  EXPECT_TRUE(parse_effect_list("filesystem,network,secret,capability", mask));
  EXPECT_TRUE((mask & Effect::Filesystem) != 0);
  EXPECT_TRUE((mask & Effect::Network) != 0);
  EXPECT_TRUE((mask & Effect::Secret) != 0);
  EXPECT_TRUE((mask & Effect::Capability) != 0);
  EXPECT_EQ(format_effect_mask(mask), "filesystem,network,secret,capability");
  EXPECT_FALSE(parse_effect_list("unknown_effect", mask));
}

// ---------------------------------------------------------------------------
// 2. FFI contract serialization, strict parsing, ABI & ownership validation
// ---------------------------------------------------------------------------

TEST(NveFfiContract, CanonicalRoundTripAndDeterminism) {
  const FfiContract c = make_complete_contract();
  const std::string s1 = serialize_ffi_contract(c);
  const std::string s2 = serialize_ffi_contract(c);
  EXPECT_EQ(s1, s2);

  FfiContract parsed;
  std::string err;
  ASSERT_TRUE(parse_ffi_contract(s1, parsed, err));
  EXPECT_EQ(parsed.symbol, c.symbol);
  EXPECT_EQ(parsed.dependency_name, c.dependency_name);
  EXPECT_EQ(parsed.effects, c.effects);
  EXPECT_EQ(parsed.params.size(), 1u);
  EXPECT_TRUE(parsed.is_complete());
  EXPECT_EQ(parsed.content_sha256(), c.content_sha256());
}

TEST(NveFfiContract, StrictParserRejectsTamperingAndNonCanonical) {
  const FfiContract c = make_complete_contract();
  const std::string valid = serialize_ffi_contract(c);

  FfiContract out;
  std::string err;

  // Tampered body byte fails footer SHA-256.
  std::string tampered = valid;
  auto pos = tampered.find("ext_hash");
  ASSERT_NE(pos, std::string::npos);
  tampered[pos] = 'x';
  EXPECT_FALSE(parse_ffi_contract(tampered, out, err));

  // CRLF rejected.
  std::string crlf = valid;
  auto nl = crlf.find('\n');
  crlf.insert(nl, 1, '\r');
  EXPECT_FALSE(parse_ffi_contract(crlf, out, err));

  // Missing trailing LF rejected.
  std::string no_lf = valid.substr(0, valid.size() - 1);
  EXPECT_FALSE(parse_ffi_contract(no_lf, out, err));

  // NUL byte rejected.
  std::string with_nul = valid;
  with_nul.push_back('\0');
  EXPECT_FALSE(parse_ffi_contract(with_nul, out, err));
}

TEST(NveFfiContract, RejectsEmbeddedFooterMarker) {
  FfiContract out;
  std::string err;
  // The footer marker appears mid-line, so the body has no trailing newline.
  // This must be rejected instead of being treated as a footer.
  const std::string body = "format_version=NVE-FFI-CONTRACT-V1";
  const std::string embedded =
      body + "integrity_sha256=" + proof::sha256_hex(body) + "\n";
  EXPECT_FALSE(parse_ffi_contract(embedded, out, err));
  EXPECT_FALSE(err.empty());

  const std::string dep_body = "format_version=NVE-DEP-META-V1";
  const std::string embedded_dep =
      dep_body + "integrity_sha256=" + proof::sha256_hex(dep_body) + "\n";
  DependencyMetadata dm;
  err.clear();
  EXPECT_FALSE(parse_dependency_metadata(embedded_dep, dm, err));
  EXPECT_FALSE(err.empty());
}

TEST(NveFfiContract, RejectsDuplicateFieldsAndOutOfRangeAlignment) {
  const FfiContract c = make_complete_contract();
  const std::string valid = serialize_ffi_contract(c);
  const std::size_t footer = valid.rfind("integrity_sha256=");
  ASSERT_NE(footer, std::string::npos);
  const std::string base_body = valid.substr(0, footer);

  FfiContract out;
  std::string err;
  // A duplicate scalar field with a recomputed footer is not canonical.
  const std::string duplicate_body = base_body + "symbol=other\n";
  const std::string duplicate =
      duplicate_body + "integrity_sha256=" + proof::sha256_hex(duplicate_body) +
      "\n";
  EXPECT_FALSE(parse_ffi_contract(duplicate, out, err));
  EXPECT_NE(err.find("duplicate"), std::string::npos);

  // Alignment wider than 32 bits is rejected instead of wrapping to zero.
  std::string wide_body = base_body;
  const std::string needle = ":ptr%3Cbyte%3E:8:8:";
  const std::size_t at = wide_body.find(needle);
  ASSERT_NE(at, std::string::npos);
  wide_body.replace(at, needle.size(), ":ptr%3Cbyte%3E:8:4294967296:");
  const std::string wide =
      wide_body + "integrity_sha256=" + proof::sha256_hex(wide_body) + "\n";
  err.clear();
  EXPECT_FALSE(parse_ffi_contract(wide, out, err));
  EXPECT_NE(err.find("alignment"), std::string::npos);
}

TEST(NveFfiContract, RejectsOversizedMetadataAndLines) {
  std::string body = "format_version=NVE-FFI-CONTRACT-V1\n";
  body += "symbol=" + std::string(70u * 1024u, 'a') + "\n";
  const std::string long_line =
      body + "integrity_sha256=" + proof::sha256_hex(body) + "\n";
  FfiContract c;
  std::string err;
  EXPECT_FALSE(parse_ffi_contract(long_line, c, err));
  EXPECT_NE(err.find("line exceeds"), std::string::npos);

  const std::string huge(4u * 1024u * 1024u + 1u, 'a');
  err.clear();
  EXPECT_FALSE(parse_ffi_contract(huge, c, err));
  EXPECT_NE(err.find("size limit"), std::string::npos);

  std::string dep_body = "format_version=NVE-DEP-META-V1\n";
  dep_body += "dependency_id=" + std::string(70u * 1024u, 'a') + "\n";
  const std::string dep_long =
      dep_body + "integrity_sha256=" + proof::sha256_hex(dep_body) + "\n";
  DependencyMetadata dm;
  err.clear();
  EXPECT_FALSE(parse_dependency_metadata(dep_long, dm, err));
  EXPECT_NE(err.find("line exceeds"), std::string::npos);
  err.clear();
  EXPECT_FALSE(parse_dependency_metadata(huge, dm, err));
  EXPECT_NE(err.find("size limit"), std::string::npos);
}

TEST(NveFfiContract, AbiValidationDetectsMismatches) {
  FfiContract c = make_complete_contract();
  const auto target = AbiTargetSpec::host_default();

  // Valid case.
  EXPECT_TRUE(validate_abi_compatibility(c, target, 1, false,
                                         CallingConvention::Default).ok);

  // Calling convention mismatch.
  c.calling_convention = CallingConvention::StdCall;
  EXPECT_FALSE(validate_abi_compatibility(c, target, 1, false,
                                          CallingConvention::Win64).ok);
  c.calling_convention = CallingConvention::Default;

  // Platform mismatch.
  c.platform_constraint = "nonexistent-os";
  EXPECT_FALSE(validate_abi_compatibility(c, target, 1, false,
                                          CallingConvention::Default).ok);
  c.platform_constraint = "";

  // Param count mismatch.
  EXPECT_FALSE(validate_abi_compatibility(c, target, 2, false,
                                          CallingConvention::Default).ok);

  // Variadic mismatch.
  EXPECT_FALSE(validate_abi_compatibility(c, target, 1, true,
                                          CallingConvention::Default).ok);

  // Bad pointer size & non-power-of-two alignment.
  c.params[0].size_bytes = 4;
  c.params[0].align_bytes = 3;
  auto res = validate_abi_compatibility(c, target, 1, false,
                                        CallingConvention::Default);
  EXPECT_FALSE(res.ok);
  EXPECT_TRUE(res.issues.size() >= 2u);
}

TEST(NveFfiContract, OwnershipAliasingLifetimeValidation) {
  FfiContract c = make_complete_contract();
  EXPECT_TRUE(validate_ownership_contract(c).ok);

  // Double release risk.
  c.params[0].ownership = OwnershipMode::Release;
  c.params[0].release_rule = ReleaseRule::CallerReleases;
  EXPECT_FALSE(validate_ownership_contract(c).ok);

  // Immutable borrow marked mutable.
  c = make_complete_contract();
  c.params[0].ownership = OwnershipMode::Borrow;
  c.params[0].is_mutable = true;
  EXPECT_FALSE(validate_ownership_contract(c).ok);

  // Mutable + shared aliasing conflict.
  c = make_complete_contract();
  c.params[0].ownership = OwnershipMode::BorrowMut;
  c.params[0].is_mutable = true;
  c.params[0].alias_rule = AliasRule::Shared;
  EXPECT_FALSE(validate_ownership_contract(c).ok);

  // Retained pointer with call_duration lifetime.
  c = make_complete_contract();
  c.params[0].retains_pointer = true;
  c.params[0].lifetime_rule = LifetimeRule::CallDuration;
  EXPECT_FALSE(validate_ownership_contract(c).ok);

  // Out-of-range callback index.
  c = make_complete_contract();
  FfiCallbackContract cb;
  cb.param_index = 99;
  c.callbacks.push_back(cb);
  EXPECT_FALSE(validate_ownership_contract(c).ok);
}

// ---------------------------------------------------------------------------
// 3. Dependency verification metadata, integrity & invalidation
// ---------------------------------------------------------------------------

TEST(NveDependencyMetadata, CanonicalRoundTripAndDeterminism) {
  const DependencyMetadata m = make_dep_meta();
  const std::string s1 = serialize_dependency_metadata(m);
  const std::string s2 = serialize_dependency_metadata(m);
  EXPECT_EQ(s1, s2);

  DependencyMetadata parsed;
  std::string err;
  ASSERT_TRUE(parse_dependency_metadata(s1, parsed, err));
  EXPECT_EQ(parsed.dependency_id, m.dependency_id);
  EXPECT_EQ(parsed.version, m.version);
  EXPECT_EQ(parsed.content_sha256, m.content_sha256);
  EXPECT_EQ(parsed.body_sha256(), m.body_sha256());
}

TEST(NveDependencyMetadata, RejectsDuplicateScalarFields) {
  const DependencyMetadata m = make_dep_meta();
  const std::string valid = serialize_dependency_metadata(m);
  const std::size_t footer = valid.rfind("integrity_sha256=");
  ASSERT_NE(footer, std::string::npos);
  std::string body = valid.substr(0, footer);
  body += "dependency_id=other\n";
  const std::string duplicate =
      body + "integrity_sha256=" + proof::sha256_hex(body) + "\n";
  DependencyMetadata out;
  std::string err;
  EXPECT_FALSE(parse_dependency_metadata(duplicate, out, err));
  EXPECT_NE(err.find("duplicate"), std::string::npos);
}

TEST(NveDependencyMetadata, RejectsForgedKernelVerificationOnChecksum) {
  // Hand-craft metadata claiming checksum with verified_by_kernel=1.
  const std::string hash = proof::sha256_hex("pkg");
  std::string body =
      "format_version=NVE-DEP-META-V1\n"
      "dependency_id=evil\n"
      "version=1.0.0\n"
      "content_sha256=" + hash + "\n"
      "content_size=3\n"
      "contract_version=1.0.0\n"
      "abi_triple=x86_64-pc-windows-msvc\n"
      "pointer_size=8\n"
      "calling_convention=C\n"
      "requested_trust=independently_verified\n"
      "contract_count=0\n"
      "evidence_count=1\n"
      "evidence=checksum:" + hash + ":1.0:1\n"
      "transitive_count=0\n";
  const std::string full =
      body + "integrity_sha256=" + proof::sha256_hex(body) + "\n";

  DependencyMetadata out;
  std::string err;
  EXPECT_FALSE(parse_dependency_metadata(full, out, err));
}

TEST(NveDependencyMetadata, ChecksumCannotSatisfyIndependentlyVerified) {
  DependencyMetadata m = make_dep_meta();
  m.requested_trust_level = TrustLevel::IndependentlyVerified;
  m.evidence.clear();
  DependencyEvidenceRef cs;
  cs.kind = EvidenceKind::Checksum;
  cs.digest_sha256 = proof::sha256_hex("just-a-checksum");
  cs.verifier_version = "1.0";
  cs.verified_by_kernel = false;
  m.evidence.push_back(cs);

  TrustPolicy policy;
  const auto res = verify_dependency_metadata(
      m, AbiTargetSpec::host_default(), m.dependency_id, m.version,
      m.content_sha256, m.content_size, policy);
  EXPECT_FALSE(res.valid);
  EXPECT_EQ(res.status, DependencyStatus::EscalationAttempt);
  EXPECT_NE(res.effective_trust_level, TrustLevel::IndependentlyVerified);
}

TEST(NveDependencyMetadata, DetectsStaleVersionHashAndAbiMismatch) {
  const DependencyMetadata m = make_dep_meta();
  const auto target = AbiTargetSpec::host_default();
  TrustPolicy policy;

  // Stale version.
  auto r_ver = verify_dependency_metadata(
      m, target, m.dependency_id, "2.0.0", m.content_sha256, m.content_size,
      policy);
  EXPECT_FALSE(r_ver.valid);
  EXPECT_EQ(r_ver.status, DependencyStatus::StaleVersion);

  // Content SHA-256 mismatch.
  auto r_hash = verify_dependency_metadata(
      m, target, m.dependency_id, m.version, proof::sha256_hex("other"),
      m.content_size, policy);
  EXPECT_FALSE(r_hash.valid);
  EXPECT_EQ(r_hash.status, DependencyStatus::IntegrityMismatch);

  // ABI mismatch.
  AbiTargetSpec other_target = target;
  other_target.triple = "aarch64-unknown-linux-gnu";
  auto r_abi = verify_dependency_metadata(
      m, other_target, m.dependency_id, m.version, m.content_sha256,
      m.content_size, policy);
  EXPECT_FALSE(r_abi.valid);
  EXPECT_EQ(r_abi.status, DependencyStatus::AbiMismatch);
}

TEST(NveDependencyMetadata, TransitiveInvalidationPropagates) {
  auto base_prev = make_dep_meta("base", "1.0.0", "base-v1");
  auto mid_prev = make_dep_meta("mid", "1.0.0", "mid-v1");
  mid_prev.transitive_dependencies.push_back(
      {"base", "1.0.0", base_prev.content_sha256});
  auto app_prev = make_dep_meta("app", "1.0.0", "app-v1");
  app_prev.transitive_dependencies.push_back(
      {"mid", "1.0.0", mid_prev.content_sha256});
  auto sibling = make_dep_meta("sibling", "1.0.0", "sib-v1");

  std::map<std::string, DependencyMetadata> prev{
      {"base", base_prev},
      {"mid", mid_prev},
      {"app", app_prev},
      {"sibling", sibling},
  };

  auto curr = prev;
  curr["base"] = make_dep_meta("base", "1.0.1", "base-v2");

  const auto inv = compute_invalidation_set(prev, curr);
  // base, mid, app invalidated; sibling unaffected.
  EXPECT_EQ(inv.size(), 3u);
  bool saw_base = false, saw_mid = false, saw_app = false, saw_sib = false;
  for (const auto& id : inv) {
    if (id == "base") saw_base = true;
    if (id == "mid") saw_mid = true;
    if (id == "app") saw_app = true;
    if (id == "sibling") saw_sib = true;
  }
  EXPECT_TRUE(saw_base);
  EXPECT_TRUE(saw_mid);
  EXPECT_TRUE(saw_app);
  EXPECT_FALSE(saw_sib);
}

// ---------------------------------------------------------------------------
// 4. FfiTrustVerifier AST integration
// ---------------------------------------------------------------------------

TEST(NveFfiTrustVerifier, ProhibitedBoundaryRejectedEvenInAdvisory) {
  DiagnosticEngine diag;
  auto prog = parse_source("extern int function dangerous_c(int x);\n"
                           "int function main() { return 0; }\n",
                           diag);
  ASSERT_TRUE(prog != nullptr);

  TrustPolicy tp;
  tp.mode = TrustPolicyMode::Advisory;
  tp.symbol_overrides.push_back(
      {"dangerous_c", TrustLevel::Prohibited, NvePolicySource::Manifest, ""});

  FfiTrustVerifier verifier(diag, {}, {});
  verifier.set_trust_policy(tp);
  verifier.run({prog.get()});
  EXPECT_TRUE(has_diag_code(diag, diag::kTrustBoundaryViolation));
}

TEST(NveFfiTrustVerifier, StrictPolicyRejectsUnclassifiedExtern) {
  DiagnosticEngine diag;
  auto prog = parse_source("extern int function mystery(int x);\n"
                           "int function main() { return 0; }\n",
                           diag);
  ASSERT_TRUE(prog != nullptr);

  TrustPolicy tp;
  tp.mode = TrustPolicyMode::Strict;
  tp.min_level = TrustLevel::ContractVerified;

  FfiTrustVerifier verifier(diag, {}, {});
  verifier.set_trust_policy(tp);
  verifier.run({prog.get()});
  EXPECT_TRUE(has_diag_code(diag, diag::kTrustBoundaryViolation));
}

TEST(NveFfiTrustVerifier, ChecksExternalCallsNestedInAggregates) {
  DiagnosticEngine diag;
  auto prog = parse_source("extern int function ext_hash(int x);\n"
                           "int function main() {\n"
                           "  let int[1] vals = [ext_hash(1)];\n"
                           "  return vals[0];\n"
                           "}\n",
                           diag);
  ASSERT_TRUE(prog != nullptr);
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));

  FfiContract c = make_complete_contract("ext_hash");
  TrustPolicy tp;
  tp.mode = TrustPolicyMode::Advisory;

  FfiTrustVerifier verifier(diag, {}, {});
  verifier.set_trust_policy(tp);
  verifier.register_contract(c);
  verifier.run({prog.get()});
  EXPECT_EQ(verifier.extern_calls_checked(), 1u);
}

TEST(NveFfiTrustVerifier, DuplicateMetadataFilesFailClosed) {
  namespace fs = std::filesystem;
  const std::string stamp = std::to_string(
      static_cast<unsigned long long>(
          std::chrono::steady_clock::now().time_since_epoch().count()));
  const fs::path dir = fs::temp_directory_path();
  const fs::path contract_a = dir / ("nrqba_ffi_dup_a_" + stamp + ".txt");
  const fs::path contract_b = dir / ("nrqba_ffi_dup_b_" + stamp + ".txt");
  const fs::path meta_a = dir / ("nrqba_dep_dup_a_" + stamp + ".txt");
  const fs::path meta_b = dir / ("nrqba_dep_dup_b_" + stamp + ".txt");

  FfiContract first = make_complete_contract("ext_hash");
  FfiContract second = make_complete_contract("ext_hash");
  second.declared_trust_level = TrustLevel::IndependentlyVerified;
  {
    std::ofstream out_a(contract_a, std::ios::binary | std::ios::trunc);
    out_a << serialize_ffi_contract(first);
    std::ofstream out_b(contract_b, std::ios::binary | std::ios::trunc);
    out_b << serialize_ffi_contract(second);
  }
  DependencyMetadata dep_a = make_dep_meta("crypto_ext", "1.2.0", "a");
  DependencyMetadata dep_b = make_dep_meta("crypto_ext", "1.2.1", "b");
  {
    std::ofstream out_a(meta_a, std::ios::binary | std::ios::trunc);
    out_a << serialize_dependency_metadata(dep_a);
    std::ofstream out_b(meta_b, std::ios::binary | std::ios::trunc);
    out_b << serialize_dependency_metadata(dep_b);
  }

  DiagnosticEngine diag;
  auto prog = parse_source("extern int function ext_hash(int x);\n"
                           "int function main() { return 0; }\n",
                           diag);
  ASSERT_TRUE(prog != nullptr);

  TrustPolicy tp;
  tp.mode = TrustPolicyMode::Advisory;
  tp.metadata_paths = {contract_a.string(), contract_b.string(),
                       meta_a.string(), meta_b.string()};

  FfiTrustVerifier verifier(diag, {}, {});
  verifier.set_trust_policy(tp);
  verifier.run({prog.get()});

  bool saw_contract_dup = false;
  bool saw_dep_dup = false;
  for (const Diagnostic& d : diag.diagnostics()) {
    if (d.code == diag::kDependencyMetadataViolation &&
        d.message.find("duplicate FFI contract") != std::string::npos) {
      saw_contract_dup = true;
    }
    if (d.code == diag::kDependencyMetadataViolation &&
        d.message.find("duplicate dependency metadata") != std::string::npos) {
      saw_dep_dup = true;
    }
  }
  EXPECT_TRUE(saw_contract_dup);
  EXPECT_TRUE(saw_dep_dup);

  std::error_code ec;
  fs::remove(contract_a, ec);
  fs::remove(contract_b, ec);
  fs::remove(meta_a, ec);
  fs::remove(meta_b, ec);
}

TEST(NveFfiTrustVerifier, EscalationWithoutKernelEvidenceFailsClosed) {
  DiagnosticEngine diag;
  auto prog = parse_source("extern int function claimed(ptr<byte> buf);\n"
                           "int function main() { return 0; }\n",
                           diag);
  ASSERT_TRUE(prog != nullptr);

  FfiContract c = make_complete_contract("claimed");
  c.declared_trust_level = TrustLevel::IndependentlyVerified;

  TrustPolicy tp;
  tp.mode = TrustPolicyMode::Advisory;

  FfiTrustVerifier verifier(diag, {}, {});
  verifier.set_trust_policy(tp);
  verifier.register_contract(c);
  verifier.run({prog.get()});
  EXPECT_TRUE(has_diag_code(diag, diag::kTrustBoundaryViolation));
}

TEST(NveFfiContract, S13SerializedMetadataMutationFuzz) {
  const std::string contract = serialize_ffi_contract(make_complete_contract());
  const std::string meta =
      serialize_dependency_metadata(make_dep_meta("crypto_ext", "1.2.0", "a"));
  FfiContract parsed_contract;
  DependencyMetadata parsed_meta;
  std::string err;
  ASSERT_TRUE(parse_ffi_contract(contract, parsed_contract, err));
  ASSERT_TRUE(parse_dependency_metadata(meta, parsed_meta, err));

  // Every proper prefix is rejected for both formats.
  for (std::size_t len = 0; len < contract.size(); ++len) {
    FfiContract out;
    std::string e;
    EXPECT_FALSE(parse_ffi_contract(contract.substr(0, len), out, e));
  }
  for (std::size_t len = 0; len < meta.size(); ++len) {
    DependencyMetadata out;
    std::string e;
    EXPECT_FALSE(parse_dependency_metadata(meta.substr(0, len), out, e));
  }

  // Deterministic mutations fail closed or re-serialize identically.
  for (std::size_t pos = 0; pos < contract.size(); pos += 11) {
    std::string mutated = contract;
    mutated[pos] = mutated[pos] == 'X' ? 'Y' : 'X';
    FfiContract out;
    std::string e;
    if (parse_ffi_contract(mutated, out, e)) {
      EXPECT_EQ(serialize_ffi_contract(out), mutated);
    }
  }
  for (std::size_t pos = 0; pos < meta.size(); pos += 11) {
    std::string mutated = meta;
    mutated[pos] = mutated[pos] == 'X' ? 'Y' : 'X';
    DependencyMetadata out;
    std::string e;
    if (parse_dependency_metadata(mutated, out, e)) {
      EXPECT_EQ(serialize_dependency_metadata(out), mutated);
    }
  }

  // Raw CR and NUL bytes injected anywhere fail closed.
  for (std::size_t pos = 0; pos < contract.size(); pos += 29) {
    FfiContract out;
    std::string e;
    std::string cr = contract;
    cr.insert(pos, 1, '\r');
    EXPECT_FALSE(parse_ffi_contract(cr, out, e));
    std::string nul = contract;
    nul.insert(pos, 1, '\0');
    EXPECT_FALSE(parse_ffi_contract(nul, out, e));
  }
}

TEST(NveDependencyMetadata, S13NonProofEvidenceNeverSatisfiesIndependentTrust) {
  TrustPolicy policy;
  const auto target = AbiTargetSpec::host_default();
  for (EvidenceKind kind :
       {EvidenceKind::Checksum, EvidenceKind::Signature,
        EvidenceKind::RegistryClaim}) {
    DependencyMetadata m = make_dep_meta("crypto_ext", "1.2.0", "payload");
    m.requested_trust_level = TrustLevel::IndependentlyVerified;
    m.evidence.clear();
    DependencyEvidenceRef ref;
    ref.kind = kind;
    ref.digest_sha256 = proof::sha256_hex("evidence");
    ref.verifier_version = "1.0";
    ref.verified_by_kernel = false;
    m.evidence.push_back(ref);
    EXPECT_FALSE(m.has_independent_evidence());
    const auto res = verify_dependency_metadata(
        m, target, m.dependency_id, m.version, m.content_sha256,
        m.content_size, policy);
    EXPECT_FALSE(res.valid);
    EXPECT_EQ(res.status, DependencyStatus::EscalationAttempt);
    EXPECT_NE(res.effective_trust_level, TrustLevel::IndependentlyVerified);
    EXPECT_NE(res.effective_trust_level, TrustLevel::ContractVerified);
  }
  // Claiming verified_by_kernel on a non-proof evidence kind cannot be parsed.
  DependencyMetadata m = make_dep_meta("crypto_ext", "1.2.0", "payload");
  m.evidence.clear();
  DependencyEvidenceRef forged;
  forged.kind = EvidenceKind::Checksum;
  forged.digest_sha256 = proof::sha256_hex("payload");
  forged.verifier_version = "1.0";
  forged.verified_by_kernel = true;
  m.evidence.push_back(forged);
  const std::string serialized = serialize_dependency_metadata(m);
  DependencyMetadata roundtrip;
  std::string error;
  ASSERT_TRUE(parse_dependency_metadata(serialized, roundtrip, error));
  ASSERT_EQ(roundtrip.evidence.size(), std::size_t{1});
  EXPECT_FALSE(roundtrip.evidence[0].verified_by_kernel);
  EXPECT_TRUE(serialized.find(":0\n") != std::string::npos);
}

TEST(NveFfiContract, S13RoundTripSpecialSymbolsAndAbiRejections) {
  FfiContract c = make_complete_contract("sym|with;separators%25");
  const std::string text = serialize_ffi_contract(c);
  FfiContract parsed;
  std::string err;
  ASSERT_TRUE(parse_ffi_contract(text, parsed, err));
  EXPECT_EQ(parsed.symbol, c.symbol);
  EXPECT_EQ(parsed.content_sha256(), c.content_sha256());
  const auto target = AbiTargetSpec::host_default();

  FfiContract wrong_count = c;
  const auto count_res =
      validate_abi_compatibility(wrong_count, target, 2, false,
                                 CallingConvention::Default);
  EXPECT_FALSE(count_res.ok);
  FfiContract wrong_cc = c;
  wrong_cc.calling_convention = CallingConvention::StdCall;
  EXPECT_FALSE(validate_abi_compatibility(wrong_cc, target, 1, false,
                                          CallingConvention::Cdecl).ok);
  FfiContract wrong_size = c;
  wrong_size.params[0].size_bytes += 1;
  EXPECT_FALSE(validate_abi_compatibility(wrong_size, target, 1, false,
                                          CallingConvention::Default).ok);
  FfiContract bad_align = c;
  bad_align.params[0].align_bytes = 3;
  EXPECT_FALSE(validate_ffi_contract(bad_align, target, 1, false,
                                     CallingConvention::Default).ok);
  FfiContract variadic_mismatch = c;
  variadic_mismatch.variadic = true;
  variadic_mismatch.fixed_param_count = 0;
  EXPECT_FALSE(validate_abi_compatibility(variadic_mismatch, target, 1, false,
                                          CallingConvention::Default).ok);
}

TEST(NveFfiTrustVerifier, DuplicateProgrammaticRegistrationFailsClosed) {
  DiagnosticEngine diag;
  auto prog = parse_source("extern int function ext_hash(int x);\n"
                           "int function main() { return 0; }\n",
                           diag);
  ASSERT_TRUE(prog != nullptr);

  TrustPolicy tp;
  tp.mode = TrustPolicyMode::Advisory;

  FfiTrustVerifier verifier(diag, {}, {});
  verifier.set_trust_policy(tp);
  FfiContract first = make_complete_contract("ext_hash");
  FfiContract second = make_complete_contract("ext_hash");
  second.declared_trust_level = TrustLevel::IndependentlyVerified;
  verifier.register_contract(first);
  verifier.register_contract(second);

  DependencyMetadata dep_first = make_dep_meta("crypto_ext", "1.2.0", "a");
  DependencyMetadata dep_second = make_dep_meta("crypto_ext", "1.2.1", "b");
  verifier.register_dependency_metadata(dep_first);
  verifier.register_dependency_metadata(dep_second);

  const std::size_t errors = verifier.run({prog.get()});
  EXPECT_TRUE(errors >= 2u);
  bool saw_contract_dup = false;
  bool saw_dep_dup = false;
  for (const Diagnostic& d : diag.diagnostics()) {
    if (d.code == diag::kDependencyMetadataViolation &&
        d.message.find("duplicate FFI contract for symbol 'ext_hash'") !=
            std::string::npos) {
      saw_contract_dup = true;
    }
    if (d.code == diag::kDependencyMetadataViolation &&
        d.message.find("duplicate dependency metadata for 'crypto_ext'") !=
            std::string::npos) {
      saw_dep_dup = true;
    }
  }
  EXPECT_TRUE(saw_contract_dup);
  EXPECT_TRUE(saw_dep_dup);
  EXPECT_EQ(verifier.metadata_errors(), 2u);
}
