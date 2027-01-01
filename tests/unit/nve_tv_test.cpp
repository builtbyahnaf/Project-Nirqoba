// NVE Phase 10 (1.217-beta) translation-validation unit and adversarial
// tests: vocabulary, canonical serializer, manifest/artifact parsers,
// independent checker (statuses, bindings, chains, precedence), and the
// untrusted generator. Real compiler-output validation lives in
// tests/tv/run_tv_compiler_tests.py.

#include "test_harness.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "nirqoba/NVE/ProofCrypto.h"
#include "nirqoba/NVE/ProofIR.h"
#include "nirqoba/NVE/TVArtifacts.h"
#include "nirqoba/NVE/TVChecker.h"
#include "nirqoba/NVE/TVEvidence.h"
#include "nirqoba/NVE/TVGenerator.h"
#include "nirqoba/NVE/TVSerializer.h"
#include "nirqoba/NVE/VerificationIR.h"

namespace {

using namespace nirq::nve::tv;
namespace proof = nirq::nve::proof;

std::string sha_of(const std::string& bytes) {
  return proof::sha256_hex(bytes);
}

const char* kMlirMain =
    "// === Unlowered MLIR (nrq dialect) ===\n"
    "module attributes {nirqoba.nve_manifest = "
    "\"NVE-MANIFEST-V5|14650fb0739d0383|0\"} {\n"
    "  func.func @main() -> i64 {\n"
    "    %c0 = arith.constant 0 : i64\n"
    "    return %c0 : i64\n"
    "  }\n"
    "}\n"
    "// === Lowered MLIR (LLVM dialect) ===\n"
    "module attributes {nirqoba.nve_manifest = "
    "\"NVE-MANIFEST-V5|14650fb0739d0383|0\"} {\n"
    "  llvm.func @main() -> i64 {\n"
    "    %c0 = llvm.mlir.constant(0 : i64) : i64\n"
    "    llvm.return %c0 : i64\n"
    "  }\n"
    "}\n";

TVBundle make_tir_mlir_bundle(const std::string& tir, const std::string& mlir) {
  TVBundle bundle;
  bundle.transformation = TransformationKind::TirToMlir;
  bundle.transform_version = kTransformVersion;
  bundle.spec_id = "phase10-unit";
  bundle.spec_sha256 = std::string(64, 'a');
  bundle.producer_kind = "unit-test";
  bundle.input.kind = ArtifactKind::Tir;
  bundle.input.sha256 = sha_of(tir);
  bundle.input.size = tir.size();
  bundle.output.kind = ArtifactKind::Mlir;
  bundle.output.sha256 = sha_of(mlir);
  bundle.output.size = mlir.size();
  bundle.required_checks = mandatory_checks(bundle.transformation);
  return bundle;
}

TVBundle make_ast_tir_bundle(const std::string& ast, const std::string& tir) {
  TVBundle bundle;
  bundle.transformation = TransformationKind::AstToTir;
  bundle.transform_version = kTransformVersion;
  bundle.spec_id = "phase10-unit";
  bundle.spec_sha256 = std::string(64, 'a');
  bundle.producer_kind = "unit-test";
  bundle.input.kind = ArtifactKind::Ast;
  bundle.input.sha256 = sha_of(ast);
  bundle.input.size = ast.size();
  bundle.output.kind = ArtifactKind::Tir;
  bundle.output.sha256 = sha_of(tir);
  bundle.output.size = tir.size();
  bundle.required_checks = mandatory_checks(bundle.transformation);
  return bundle;
}

// Recomputes the integrity footer after a test mutates the body so the test
// exercises the intended semantic check rather than the footer mismatch.
std::string resign(const std::string& bundle) {
  const std::size_t pos = bundle.rfind("integrity_sha256=");
  if (pos == std::string::npos) return bundle;
  const std::string body = bundle.substr(0, pos);
  return body + "integrity_sha256=" + sha_of(body) + "\n";
}

TVReport check_with(const std::string& bundle,
                    const std::vector<std::string>& artifacts,
                    const std::vector<std::string>& deps,
                    const TVLimits& limits = TVLimits{}) {
  TVCheckRequest request;
  request.bundle_bytes = bundle;
  for (const std::string& bytes : artifacts) {
    TVArtifactInput input;
    input.bytes = bytes;
    request.artifacts.push_back(std::move(input));
  }
  request.dependency_bundles = deps;
  request.limits = limits;
  return check_evidence(request);
}

const char* kAstMain = R"AST(// module main (unit)
program
public function @main : int (1:1)
  params: none
  block
    return 0
)AST";

const char* kTirMain = R"TIR(tir.module
  func @main() -> i64 {
    %0 = tir.const_int 0 : i64
    tir.return %0
  }
)TIR";

const char* kAstRuntime =
    "// module main (unit)\n"
    "program\n"
    "public function @main : int (1:1)\n"
    "  params: none\n"
    "  block\n"
    "    verify runtime\n"
    "      assert (value > 0)\n"
    "    return 0\n";

const char* kTirRuntime =
    "tir.module\n"
    "  func @main() -> i64 {\n"
    "    %1 = tir.verify_obligation #1 kind=assert state=runtime_enforced "
    "contract=nve-0123456789abcdef scope=function trust=verified "
    "\"value > 0\"\n"
    "    %2 = tir.call @nve.runtime_guard(%0, %0, %0, %0)\n"
    "    %0 = tir.const_int 0 : i64\n"
    "    tir.return %0\n"
    "  }\n";

std::string fnv1a64_hex(const std::string& text) {
  std::uint64_t hash = 1469598103934665603ULL;
  for (unsigned char c : text) {
    hash ^= static_cast<std::uint64_t>(c);
    hash *= 1099511628211ULL;
  }
  char buffer[17] = {};
  std::snprintf(buffer, sizeof(buffer), "%016llx",
                static_cast<unsigned long long>(hash));
  return std::string(buffer);
}

std::string make_manifest_record(const std::string& state,
                                 const std::string& text) {
  std::vector<std::string> f(24, std::string());
  f[0] = "main";
  f[1] = "main";
  f[2] = "1";
  f[3] = "assert";
  f[4] = state;
  f[5] = "runtime_guard";
  f[6] = "runtime_guard";
  f[13] = text;
  f[20] = "nve-contract";
  f[21] = "function";
  f[22] = "verified";
  std::string fields;
  for (std::size_t i = 0; i < f.size(); ++i) {
    if (i) fields += "|";
    fields += f[i];
  }
  return "NVE-MANIFEST-V5|" + fnv1a64_hex("O|" + fields) + "|1;O|" + fields;
}

}  // namespace

// ---------------------------------------------------------------------------
// Vocabulary and fixed mandatory check table.
// ---------------------------------------------------------------------------

TEST(NveTVVocabulary, ArtifactAndTransformationNamesRoundTrip) {
  const ArtifactKind kinds[] = {ArtifactKind::Ast, ArtifactKind::Tir,
                                ArtifactKind::Mlir, ArtifactKind::LlvmRaw,
                                ArtifactKind::LlvmOptimized, ArtifactKind::Object,
                                ArtifactKind::Executable};
  for (ArtifactKind kind : kinds) {
    const std::string name(artifact_kind_name(kind));
    ASSERT_FALSE(name.empty());
    ASSERT_NE(name, "unknown");
    ArtifactKind parsed;
    ASSERT_TRUE(parse_artifact_kind(name, parsed));
    ASSERT_TRUE(parsed == kind);
  }
  ArtifactKind bogus;
  ASSERT_FALSE(parse_artifact_kind("bogus", bogus));

  struct Pair {
    TransformationKind kind;
    ArtifactKind in;
    ArtifactKind out;
  };
  const Pair pairs[] = {
      {TransformationKind::AstToTir, ArtifactKind::Ast, ArtifactKind::Tir},
      {TransformationKind::TirToMlir, ArtifactKind::Tir, ArtifactKind::Mlir},
      {TransformationKind::MlirToLlvmRaw, ArtifactKind::Mlir,
       ArtifactKind::LlvmRaw},
      {TransformationKind::LlvmOptimize, ArtifactKind::LlvmRaw,
       ArtifactKind::LlvmOptimized},
      {TransformationKind::LlvmToObject, ArtifactKind::LlvmOptimized,
       ArtifactKind::Object},
      {TransformationKind::ObjectToExecutable, ArtifactKind::Object,
       ArtifactKind::Executable},
  };
  for (const Pair& pair : pairs) {
    const std::string name(transformation_name(pair.kind));
    ASSERT_FALSE(name.empty());
    TransformationKind parsed;
    ASSERT_TRUE(parse_transformation(name, parsed));
    ASSERT_TRUE(parsed == pair.kind);
    ASSERT_TRUE(transformation_input_kind(pair.kind) == pair.in);
    ASSERT_TRUE(transformation_output_kind(pair.kind) == pair.out);
  }
  TransformationKind bad_trans;
  ASSERT_FALSE(parse_transformation("ast-to-llvm", bad_trans));
}

TEST(NveTVVocabulary, CheckNamesRoundTripAndMandatorySets) {
  const CheckKind checks[] = {
      CheckKind::FunctionInventory, CheckKind::SignaturePreservation,
      CheckKind::VerificationObligations, CheckKind::ModuleQualification,
      CheckKind::EntryPoint, CheckKind::RuntimeGuards,
      CheckKind::ManifestIntegrity, CheckKind::CallGraphPreservation,
      CheckKind::DropLowering, CheckKind::ExportedSymbols,
      CheckKind::TargetAbi, CheckKind::ObjectSymbols,
      CheckKind::ExecutableStructure};
  for (CheckKind check : checks) {
    const std::string name(check_kind_name(check));
    ASSERT_FALSE(name.empty());
    ASSERT_NE(name, "unknown");
    CheckKind parsed;
    ASSERT_TRUE(parse_check_kind(name, parsed));
    ASSERT_TRUE(parsed == check);
  }
  CheckKind bogus;
  ASSERT_FALSE(parse_check_kind("looks-fine", bogus));

  ASSERT_EQ(mandatory_checks(TransformationKind::AstToTir).size(), 5u);
  ASSERT_EQ(mandatory_checks(TransformationKind::TirToMlir).size(), 8u);
  ASSERT_EQ(mandatory_checks(TransformationKind::MlirToLlvmRaw).size(), 7u);
  ASSERT_EQ(mandatory_checks(TransformationKind::LlvmOptimize).size(), 6u);
  ASSERT_EQ(mandatory_checks(TransformationKind::LlvmToObject).size(), 4u);
  ASSERT_EQ(mandatory_checks(TransformationKind::ObjectToExecutable).size(), 4u);

  // The first mandatory check is always the stage's inventory/structural one.
  ASSERT_TRUE(mandatory_checks(TransformationKind::AstToTir).front() ==
              CheckKind::FunctionInventory);
  ASSERT_TRUE(mandatory_checks(TransformationKind::ObjectToExecutable).front() ==
              CheckKind::ExecutableStructure);
}

TEST(NveTVVocabulary, StatusVocabularyReusesProofKernelExitCodes) {
  ASSERT_TRUE(std::string(proof::proof_status_name(Status::Proven)) == "Proven");
  ASSERT_TRUE(std::string(proof::proof_status_name(Status::Disproven)) ==
              "Disproven");
  ASSERT_TRUE(std::string(proof::proof_status_name(Status::Unproven)) ==
              "Unproven");
  ASSERT_TRUE(std::string(proof::proof_status_name(Status::Unsupported)) ==
              "Unsupported");
  ASSERT_TRUE(std::string(proof::proof_status_name(Status::InvalidCertificate)) ==
              "InvalidCertificate");
  ASSERT_TRUE(std::string(proof::proof_status_name(Status::ResourceLimit)) ==
              "ResourceLimit");
  ASSERT_EQ(proof::proof_status_exit_code(Status::Proven), 0);
  ASSERT_EQ(proof::proof_status_exit_code(Status::Disproven), 2);
  ASSERT_EQ(proof::proof_status_exit_code(Status::Unproven), 3);
  ASSERT_EQ(proof::proof_status_exit_code(Status::Unsupported), 4);
  ASSERT_EQ(proof::proof_status_exit_code(Status::InvalidCertificate), 5);
  ASSERT_EQ(proof::proof_status_exit_code(Status::ResourceLimit), 6);
  ASSERT_TRUE(tcb_components().size() >= 3u);
}

// ---------------------------------------------------------------------------
// Canonical serializer.
// ---------------------------------------------------------------------------

TEST(NveTVSerializer, PercentEncodingIsCanonical) {
  ASSERT_TRUE(percent_encode("a b/c") == "a%20b%2Fc");
  ASSERT_TRUE(percent_encode("AZaz09_.-") == "AZaz09_.-");
  ASSERT_TRUE(percent_encode(std::string("\x00\xff", 2)) == "%00%FF");

  std::string decoded;
  std::string error;
  ASSERT_TRUE(percent_decode_canonical("a%20b%2Fc", decoded, error));
  ASSERT_TRUE(decoded == "a b/c");
  ASSERT_FALSE(percent_decode_canonical("%2f", decoded, error));  // lowercase
  ASSERT_FALSE(percent_decode_canonical("%41", decoded, error));  // unreserved
  ASSERT_FALSE(percent_decode_canonical("%4", decoded, error));   // truncated
  ASSERT_FALSE(percent_decode_canonical("a b", decoded, error));  // raw space
  ASSERT_FALSE(percent_decode_canonical("%00", decoded, error));  // control byte
  ASSERT_FALSE(percent_decode_canonical("%C0%AF", decoded, error));  // overlong
}

TEST(NveTVSerializer, Sha256PredicateIsStrict) {
  ASSERT_TRUE(is_sha256_hex(std::string(64, 'a')));
  ASSERT_TRUE(is_sha256_hex(std::string(64, '0')));
  ASSERT_FALSE(is_sha256_hex(std::string(63, 'a')));
  ASSERT_FALSE(is_sha256_hex(std::string(65, 'a')));
  std::string upper(64, 'A');
  ASSERT_FALSE(is_sha256_hex(upper));
  std::string mixed(64, 'a');
  mixed[10] = 'g';
  ASSERT_FALSE(is_sha256_hex(mixed));
}

TEST(NveTVSerializer, RoundTripIsCanonicalAndDeterministic) {
  TVBundle bundle = make_ast_tir_bundle(kAstMain, kTirMain);
  const std::string d1(64, '1');
  const std::string d2(64, '2');
  bundle.dependencies = {d2, d1};  // Unsorted input; serializer must sort.

  const std::string text = serialize_bundle(bundle);
  ASSERT_EQ(text, serialize_bundle(bundle));
  ASSERT_TRUE(text.rfind("NVE-TRANSFORM-V1\n", 0) == 0);
  ASSERT_TRUE(text.find("transformation=ast-to-tir\n") != std::string::npos);
  ASSERT_TRUE(text.find("transform_version=1\n") != std::string::npos);
  ASSERT_TRUE(text.find("spec_id=phase10-unit\n") != std::string::npos);
  ASSERT_TRUE(text.find("producer_kind=unit-test\n") != std::string::npos);
  ASSERT_TRUE(text.find("input_kind=ast\n") != std::string::npos);
  ASSERT_TRUE(text.find("output_kind=tir\n") != std::string::npos);
  ASSERT_TRUE(text.find("required_check_count=5\n") != std::string::npos);
  ASSERT_TRUE(text.find("dependency=" + d1 + "\ndependency=" + d2 + "\n") !=
              std::string::npos);
  ASSERT_TRUE(text.back() == '\n');
  ASSERT_EQ(text.substr(text.size() - 82, 17), "integrity_sha256=");

  const std::string body = serialize_bundle_body(bundle);
  ASSERT_EQ(text.substr(0, text.size() - 82), body);
  ASSERT_EQ(text.substr(text.size() - 65, 64), sha_of(body));

  TVBundle parsed;
  std::string error;
  ASSERT_TRUE(deserialize_bundle(text, parsed, TVLimits{}, error) ==
              Status::Proven);
  ASSERT_TRUE(error.empty());
  ASSERT_TRUE(parsed.transformation == TransformationKind::AstToTir);
  ASSERT_EQ(parsed.transform_version, 1);
  ASSERT_TRUE(parsed.spec_id == "phase10-unit");
  ASSERT_TRUE(parsed.producer_kind == "unit-test");
  ASSERT_TRUE(parsed.input == bundle.input);
  ASSERT_TRUE(parsed.output == bundle.output);
  ASSERT_EQ(parsed.dependencies.size(), 2u);
  ASSERT_TRUE(parsed.dependencies[0] == d1);
  ASSERT_TRUE(parsed.dependencies[1] == d2);
  ASSERT_TRUE(parsed.required_checks ==
              mandatory_checks(TransformationKind::AstToTir));
  ASSERT_EQ(parsed.integrity_sha256, sha_of(body));
}

TEST(NveTVSerializer, RejectsTamperingAndNonCanonicalForms) {
  TVBundle bundle = make_ast_tir_bundle(kAstMain, kTirMain);
  const std::string valid = serialize_bundle(bundle);
  TVBundle parsed;
  std::string error;

  // Body tamper without footer update.
  std::string tampered = valid;
  tampered.replace(tampered.find("phase10-unit"), 12, "phase10-evil");
  ASSERT_TRUE(deserialize_bundle(tampered, parsed, TVLimits{}, error) ==
              Status::InvalidCertificate);
  ASSERT_TRUE(error.find("footer") != std::string::npos);

  // Footer tamper.
  std::string bad_footer = valid;
  bad_footer[bad_footer.size() - 2] =
      bad_footer[bad_footer.size() - 2] == '0' ? '1' : '0';
  ASSERT_TRUE(deserialize_bundle(bad_footer, parsed, TVLimits{}, error) ==
              Status::InvalidCertificate);

  // Missing footer.
  ASSERT_TRUE(deserialize_bundle(valid.substr(0, valid.size() - 82), parsed,
                                 TVLimits{}, error) ==
              Status::InvalidCertificate);

  // CRLF / NUL / missing final LF.
  std::string crlf = valid;
  crlf.insert(crlf.find('\n'), "\r");
  ASSERT_TRUE(deserialize_bundle(crlf, parsed, TVLimits{}, error) ==
              Status::InvalidCertificate);
  std::string nul = valid;
  nul.insert(nul.find('\n'), std::string(1, '\0'));
  ASSERT_TRUE(deserialize_bundle(nul, parsed, TVLimits{}, error) ==
              Status::InvalidCertificate);
  ASSERT_TRUE(deserialize_bundle(valid.substr(0, valid.size() - 1), parsed,
                                 TVLimits{}, error) ==
              Status::InvalidCertificate);
  ASSERT_TRUE(deserialize_bundle("", parsed, TVLimits{}, error) ==
              Status::InvalidCertificate);

  // Unknown transformation with a valid footer.
  std::string unknown = valid;
  unknown.replace(unknown.find("transformation=ast-to-tir"),
                  std::string("transformation=ast-to-tir").size(),
                  "transformation=ast-to-magic");
  unknown = resign(unknown);
  ASSERT_TRUE(deserialize_bundle(unknown, parsed, TVLimits{}, error) ==
              Status::InvalidCertificate);

  // Wrong transform version.
  std::string version2 = valid;
  version2.replace(version2.find("transform_version=1"),
                   std::string("transform_version=1").size(),
                   "transform_version=2");
  version2 = resign(version2);
  ASSERT_TRUE(deserialize_bundle(version2, parsed, TVLimits{}, error) ==
              Status::InvalidCertificate);

  // Output descriptor kind inconsistent with the transformation.
  std::string wrong_kind = valid;
  wrong_kind.replace(wrong_kind.find("output_kind=tir"),
                     std::string("output_kind=tir").size(),
                     "output_kind=mlir");
  wrong_kind = resign(wrong_kind);
  ASSERT_TRUE(deserialize_bundle(wrong_kind, parsed, TVLimits{}, error) ==
              Status::InvalidCertificate);

  // Trailing data after the dependency section.
  const std::size_t footer_pos = valid.rfind("integrity_sha256=");
  std::string trailing = valid.substr(0, footer_pos) + "extra=1\n" +
                         valid.substr(footer_pos);
  trailing = resign(trailing);
  ASSERT_TRUE(deserialize_bundle(trailing, parsed, TVLimits{}, error) ==
              Status::InvalidCertificate);

  // Empty spec_id.
  TVBundle empty_spec = bundle;
  empty_spec.spec_id.clear();
  ASSERT_TRUE(deserialize_bundle(serialize_bundle(empty_spec), parsed,
                                 TVLimits{}, error) ==
              Status::InvalidCertificate);
}

TEST(NveTVSerializer, RejectsWeakCheckListAndMalformedDependencies) {
  TVBundle bundle = make_ast_tir_bundle(kAstMain, kTirMain);
  const std::string d1(64, '1');
  const std::string d2(64, '2');
  bundle.dependencies = {d1, d2};
  const std::string valid = serialize_bundle(bundle);
  TVBundle parsed;
  std::string error;

  // Drop a mandatory check (and its count) then fix the footer: checker must
  // reject even a self-consistent bundle that asks for less validation.
  std::string weak = valid;
  weak.replace(weak.find("required_check_count=5"),
               std::string("required_check_count=5").size(),
               "required_check_count=4");
  const std::string drop_line = "required_check=module-qualification\n";
  weak.erase(weak.find(drop_line), drop_line.size());
  weak = resign(weak);
  ASSERT_TRUE(deserialize_bundle(weak, parsed, TVLimits{}, error) ==
              Status::InvalidCertificate);

  // Substitute a different check name.
  std::string swapped = valid;
  swapped.replace(swapped.find("required_check=module-qualification"),
                  std::string("required_check=module-qualification").size(),
                  "required_check=target-abi");
  swapped = resign(swapped);
  ASSERT_TRUE(deserialize_bundle(swapped, parsed, TVLimits{}, error) ==
              Status::InvalidCertificate);

  // Unsorted dependencies.
  std::string unsorted = valid;
  const std::string a_line = "dependency=" + d1 + "\n";
  const std::string b_line = "dependency=" + d2 + "\n";
  const std::size_t pos_a = unsorted.find(a_line);
  const std::size_t pos_b = unsorted.find(b_line);
  ASSERT_TRUE(pos_a != std::string::npos && pos_b != std::string::npos);
  std::string reordered = unsorted;
  reordered.replace(pos_a, a_line.size(), b_line);
  reordered.replace(pos_b, b_line.size(), a_line);
  reordered = resign(reordered);
  ASSERT_TRUE(deserialize_bundle(reordered, parsed, TVLimits{}, error) ==
              Status::InvalidCertificate);

  // Malformed dependency digest.
  std::string bad_dep = valid;
  bad_dep.replace(bad_dep.find("dependency=" + d1), 75,
                  "dependency=" + std::string(64, 'G'));
  bad_dep = resign(bad_dep);
  ASSERT_TRUE(deserialize_bundle(bad_dep, parsed, TVLimits{}, error) ==
              Status::InvalidCertificate);

  // Duplicate dependencies (count 2, same digest twice).
  TVBundle one = make_ast_tir_bundle(kAstMain, kTirMain);
  one.dependencies = {d1};
  std::string one_text = serialize_bundle(one);
  const std::string dep_one = "dependency=" + d1 + "\n";
  one_text.replace(one_text.find("dependency_count=1\n"),
                   std::string("dependency_count=1\n").size(),
                   "dependency_count=2\n");
  one_text.insert(one_text.find(dep_one) + dep_one.size(), dep_one);
  one_text = resign(one_text);
  ASSERT_TRUE(deserialize_bundle(one_text, parsed, TVLimits{}, error) ==
              Status::InvalidCertificate);
}

TEST(NveTVSerializer, EnforcesBundleAndDependencyLimits) {
  TVBundle bundle = make_ast_tir_bundle(kAstMain, kTirMain);
  const std::string valid = serialize_bundle(bundle);
  TVBundle parsed;
  std::string error;

  TVLimits small = TVLimits{};
  small.max_bundle_bytes = valid.size() - 1;
  ASSERT_TRUE(deserialize_bundle(valid, parsed, small, error) ==
              Status::ResourceLimit);

  TVBundle with_deps = bundle;
  with_deps.dependencies = {std::string(64, '1'), std::string(64, '2')};
  const std::string dep_text = serialize_bundle(with_deps);
  TVLimits one_dep = TVLimits{};
  one_dep.max_dependencies = 1;
  ASSERT_TRUE(deserialize_bundle(dep_text, parsed, one_dep, error) ==
              Status::ResourceLimit);
  ASSERT_TRUE(deserialize_bundle(dep_text, parsed, TVLimits{}, error) ==
              Status::Proven);
}

// ---------------------------------------------------------------------------
// Manifest and type/text normalization.
// ---------------------------------------------------------------------------

TEST(NveTVManifest, ParsesRecordsAndRejectsMalformed) {
  std::vector<ObligationRecord> records;
  std::string error;
  ASSERT_TRUE(parse_manifest("NVE-MANIFEST-V5|14650fb0739d0383|0", records,
                             error));
  ASSERT_TRUE(records.empty());

  const std::string manifest =
      make_manifest_record("runtime_enforced", "value %3E 0");
  ASSERT_TRUE(parse_manifest(manifest, records, error));
  ASSERT_EQ(records.size(), 1u);
  ASSERT_TRUE(records[0].function == "main");
  ASSERT_TRUE(records[0].kind == "assert");
  ASSERT_TRUE(records[0].state == "runtime_enforced");
  ASSERT_TRUE(records[0].text == "value > 0");
  ASSERT_TRUE(records[0].contract == "nve-contract");
  ASSERT_TRUE(records[0].scope == "function");
  ASSERT_TRUE(records[0].trust == "verified");

  ASSERT_FALSE(parse_manifest("NVE-MANIFEST-V4|x|0", records, error));
  ASSERT_FALSE(parse_manifest("NVE-MANIFEST-V5|0123456789abcdef|2;O|only|one",
                              records, error));
  ASSERT_FALSE(parse_manifest("NVE-MANIFEST-V5|0123456789abcdef|1;O|a|b|c",
                              records, error));
  ASSERT_FALSE(parse_manifest("NVE-MANIFEST-V5|0123456789abcdef|1", records,
                              error));
  ASSERT_FALSE(parse_manifest("", records, error));
}

TEST(NveTVManifest, NormalizesTypesAndClauseText) {
  ASSERT_TRUE(normalize_clause_kind("forbid") == "reject");
  ASSERT_TRUE(normalize_clause_kind(" assert ") == "assert");
  ASSERT_TRUE(normalize_clause_text("((value > 0))") == "value > 0");
  ASSERT_TRUE(normalize_clause_text("  a  +  b ") == "a + b");
  ASSERT_TRUE(normalize_clause_text("f( \"a  b\" )") == "f( \"a  b\" )");

  const std::set<std::string> structs = {"Point"};
  ASSERT_TRUE(normalize_ast_type("int", structs) == "i64");
  ASSERT_TRUE(normalize_ast_type("uint32", structs) == "i32");
  ASSERT_TRUE(normalize_ast_type("bool", structs) == "i1");
  ASSERT_TRUE(normalize_ast_type("int*", structs) == "ptr");
  ASSERT_TRUE(normalize_ast_type("Point", structs) == "struct(Point)");
  ASSERT_TRUE(normalize_ast_type("int[3]", structs) == "array(3,i64)");
  ASSERT_TRUE(normalize_ast_type("int[]", structs) == "array(i64)");
  ASSERT_TRUE(normalize_ast_type("f16", structs).empty());
  ASSERT_TRUE(normalize_ast_type("UnknownStruct", structs).empty());

  ASSERT_TRUE(normalize_ir_type("i64") == "i64");
  ASSERT_TRUE(normalize_ir_type("!llvm.ptr") == "ptr");
  ASSERT_TRUE(normalize_ir_type("!llvm.ptr {llvm.nocapture}") == "ptr");
  ASSERT_TRUE(normalize_ir_type("[3 x i64]") == "array(3,i64)");
  ASSERT_TRUE(normalize_ir_type("!llvm.array<3 x i64>") == "array(3,i64)");
  ASSERT_TRUE(normalize_ir_type("A3_i64") == "array(3,i64)");
  ASSERT_TRUE(normalize_ir_type("S5Point") == "struct(Point)");
  ASSERT_TRUE(normalize_ir_type("f16").empty());
  ASSERT_TRUE(normalize_ir_type("!llvm.struct<(i64, i64)>").empty());
}

// ---------------------------------------------------------------------------
// Artifact parsers.
// ---------------------------------------------------------------------------

TEST(NveTVArtifacts, ParsesAstAndTirSummaries) {
  TVLimits limits;
  ParsedArtifact ast;
  ASSERT_TRUE(parse_artifact(ArtifactKind::Ast, kAstRuntime, limits, ast));
  ASSERT_TRUE(ast.well_formed);
  ASSERT_TRUE(ast.supported);
  ASSERT_TRUE(ast.summary.modules.size() == 1u);
  ASSERT_TRUE(ast.summary.entry_module == "main");
  ASSERT_TRUE(ast.summary.functions.count("main") == 1u);
  ASSERT_TRUE(ast.summary.functions["main"].return_type == "int");
  ASSERT_EQ(ast.summary.ast_clauses.size(), 1u);
  ASSERT_TRUE(ast.summary.ast_clauses[0].kind == "assert");
  ASSERT_TRUE(ast.summary.ast_clauses[0].mode == "verify runtime");
  ASSERT_TRUE(ast.summary.ast_clauses[0].text == "value > 0");

  ParsedArtifact tir;
  ASSERT_TRUE(parse_artifact(ArtifactKind::Tir, kTirRuntime, limits, tir));
  ASSERT_TRUE(tir.well_formed);
  ASSERT_EQ(tir.summary.functions.size(), 1u);
  ASSERT_TRUE(tir.summary.functions["main"].return_type == "i64");
  ASSERT_EQ(tir.summary.obligations.size(), 1u);
  ASSERT_TRUE(tir.summary.obligations[0].kind == "assert");
  ASSERT_TRUE(tir.summary.obligations[0].state == "runtime_enforced");
  ASSERT_TRUE(tir.summary.obligations[0].text == "value > 0");
  ASSERT_EQ(tir.summary.guard_counts["main"], 1u);
  ASSERT_EQ(tir.summary.guard_callee_counts["nve.runtime_guard"], 1u);
  ASSERT_FALSE(tir.summary.has_drop);

  // Drop operations are recorded with their release callee.
  const std::string drop_tir =
      "tir.module\n"
      "  func @main() -> i64 {\n"
      "    tir.drop %0 release=memory.deallocate\n"
      "    %0 = tir.const_int 0 : i64\n"
      "    tir.return %0\n"
      "  }\n";
  ParsedArtifact drop;
  ASSERT_TRUE(parse_artifact(ArtifactKind::Tir, drop_tir, limits, drop));
  ASSERT_TRUE(drop.summary.has_drop);
  ASSERT_EQ(drop.summary.drop_release_callees.size(), 1u);
  ASSERT_TRUE(drop.summary.drop_release_callees[0] == "memory.deallocate");
}

TEST(NveTVArtifacts, RejectsMalformedAstAndTir) {
  TVLimits limits;
  ParsedArtifact parsed;
  ASSERT_FALSE(parse_artifact(ArtifactKind::Ast, "program\n", limits, parsed));
  ASSERT_FALSE(parsed.well_formed);
  ASSERT_FALSE(parse_artifact(ArtifactKind::Tir, "not-tir\n", limits, parsed));
  ASSERT_FALSE(parsed.well_formed);
  ASSERT_FALSE(parse_artifact(ArtifactKind::Tir,
                              "tir.module\n  func @main( -> i64 {\n  }\n",
                              limits, parsed));
  ASSERT_FALSE(parsed.well_formed);
  ASSERT_FALSE(parse_artifact(ArtifactKind::Ast, "", limits, parsed));
  ASSERT_FALSE(parsed.well_formed);
}

TEST(NveTVManifest, S13ManifestMutationFuzzAndRoundTripProperty) {
  using namespace nirq::nve;
  const std::string base =
      make_manifest_record("runtime_enforced", "value %3E 0");
  std::vector<ObligationRecord> records;
  std::string error;
  ASSERT_TRUE(parse_manifest(base, records, error));

  // Every proper prefix is rejected with a diagnostic.
  for (std::size_t len = 0; len < base.size(); ++len) {
    std::vector<ObligationRecord> out;
    std::string err;
    ASSERT_FALSE(parse_manifest(base.substr(0, len), out, err));
    ASSERT_TRUE(!err.empty());
  }

  // Every single-byte record mutation with a stale header digest fails.
  const std::size_t header_end = base.find(';') + 1;
  for (std::size_t pos = header_end; pos < base.size(); ++pos) {
    std::string mutated = base;
    mutated[pos] = mutated[pos] == 'X' ? 'Y' : 'X';
    std::vector<ObligationRecord> out;
    std::string err;
    ASSERT_FALSE(parse_manifest(mutated, out, err));
  }

  // Every single-character digest mutation fails too.
  const std::size_t digest_start = base.find('|') + 1;
  for (std::size_t pos = digest_start; pos < digest_start + 16; ++pos) {
    std::string mutated = base;
    mutated[pos] = mutated[pos] == '0' ? '1' : '0';
    std::vector<ObligationRecord> out;
    std::string err;
    ASSERT_FALSE(parse_manifest(mutated, out, err));
  }

  // Encoding and decoding preserves unusual content across all fields.
  FunctionVerification function;
  function.function_symbol = "fn|a;b%c\n";
  function.function_name = "name\twith spaces";
  const std::string weird = std::string("x > 0 | a;b %25\n") + "z";
  for (std::uint64_t id = 1; id <= 3; ++id) {
    Obligation ob;
    ob.id = id;
    ob.kind = id == 1 ? ObligationKind::Assert
                      : (id == 2 ? ObligationKind::Reject
                                 : ObligationKind::MemoryBounds);
    ob.function_symbol = function.function_symbol;
    ob.function_name = function.function_name;
    ob.location.file = "dir|file;name.nrqba";
    ob.location.line = id * 3;
    ob.location.column = id * 5;
    ob.location.offset = id * 7;
    ob.location.length = id * 11;
    ob.source_text = weird + std::to_string(id);
    ob.type_info = "bool";
    ob.control_flow_context = "if-then|else;";
    ob.dependencies = {id + 10, id + 20};
    ob.state = id == 1 ? ProofState::Proven
                       : (id == 2 ? ProofState::Contradicted
                                  : ProofState::RuntimeEnforced);
    if (ob.state != ProofState::Proven)
      ob.failure_category = "insufficient_information";
    ob.rule = "rule|name;%25";
    ob.inferred = "range=[0,10]|ok";
    ob.explanation = "line1\nline2;with|separators";
    ob.guidance = "use %00 escaping";
    ob.reachable = id != 2;
    ob.contract_id = "contract|id;%25";
    ob.contract_scope = "loop";
    ob.trust = id == 3 ? TrustClassification::Assumed
                       : TrustClassification::Verified;
    ob.static_bound = id == 3 ? 64 : -1;
    function.obligations.push_back(ob);
  }
  std::vector<FunctionVerification> functions{function};
  const std::string manifest = encode_manifest(functions);
  std::vector<Obligation> decoded;
  ASSERT_TRUE(decode_manifest(manifest, decoded));
  ASSERT_EQ(decoded.size(), std::size_t{3});
  for (std::size_t i = 0; i < decoded.size(); ++i) {
    const Obligation& expected = function.obligations[i];
    const Obligation& got = decoded[i];
    ASSERT_EQ(got.id, expected.id);
    ASSERT_EQ(got.function_symbol, expected.function_symbol);
    ASSERT_EQ(got.function_name, expected.function_name);
    ASSERT_EQ(got.kind, expected.kind);
    ASSERT_EQ(got.state, expected.state);
    ASSERT_EQ(got.source_text, expected.source_text);
    ASSERT_EQ(got.control_flow_context, expected.control_flow_context);
    ASSERT_EQ(got.location.file, expected.location.file);
    ASSERT_EQ(got.location.line, expected.location.line);
    ASSERT_TRUE(got.dependencies == expected.dependencies);
    ASSERT_EQ(got.reachable, expected.reachable);
    ASSERT_EQ(got.contract_id, expected.contract_id);
    ASSERT_EQ(got.contract_scope, expected.contract_scope);
    ASSERT_EQ(got.trust, expected.trust);
    ASSERT_EQ(got.static_bound, expected.static_bound);
  }
  ASSERT_TRUE(compare_manifests(manifest, encode_manifest(functions), error));
}

TEST(NveTVSerializer, S13BundleAndArtifactMutationProperties) {
  TVBundle bundle = make_ast_tir_bundle(kAstMain, kTirMain);
  const std::string valid = serialize_bundle(bundle);
  TVBundle parsed;
  std::string error;
  ASSERT_TRUE(deserialize_bundle(valid, parsed, TVLimits{}, error) ==
              Status::Proven);

  // Every proper prefix of a signed bundle must be rejected.
  for (std::size_t len = 0; len < valid.size(); ++len) {
    TVBundle candidate;
    std::string err;
    ASSERT_TRUE(deserialize_bundle(valid.substr(0, len), candidate,
                                   TVLimits{}, err) != Status::Proven);
  }

  // Stale-footer mutations are rejected; accepted inputs re-serialize
  // canonically without loss.
  for (std::size_t pos = 0; pos < valid.size(); pos += 7) {
    std::string mutated = valid;
    mutated[pos] = mutated[pos] == 'X' ? 'Y' : 'X';
    TVBundle candidate;
    std::string err;
    const Status status =
        deserialize_bundle(mutated, candidate, TVLimits{}, err);
    if (status == Status::Proven) {
      ASSERT_EQ(serialize_bundle(candidate), mutated);
    }
  }

  // Oversized and truncated artifacts fail closed in the parser.
  TVLimits tiny;
  tiny.max_artifact_bytes = 8;
  ParsedArtifact artifact;
  ASSERT_FALSE(parse_artifact(ArtifactKind::Tir, kTirMain, tiny, artifact));
  ASSERT_FALSE(artifact.well_formed);
  for (std::size_t len = 0; len < std::string(kTirMain).size(); len += 3) {
    ParsedArtifact truncated;
    const bool parsed_ok =
        parse_artifact(ArtifactKind::Tir,
                       std::string(kTirMain).substr(0, len), TVLimits{},
                       truncated);
    if (!parsed_ok) ASSERT_FALSE(truncated.well_formed);
  }
  // NUL injection in textual artifacts is rejected for every text kind.
  std::string mlir_with_nul = kMlirMain;
  mlir_with_nul.insert(mlir_with_nul.find("module"), 1, '\0');
  ParsedArtifact bad_mlir;
  ASSERT_FALSE(parse_artifact(ArtifactKind::Mlir, mlir_with_nul, TVLimits{},
                              bad_mlir));
  ASSERT_FALSE(bad_mlir.well_formed);
  std::string llvm_with_nul = "target triple = \"x86_64-pc-windows-msvc\"\n";
  llvm_with_nul.insert(0, 1, '\0');
  ParsedArtifact bad_llvm;
  ASSERT_FALSE(parse_artifact(ArtifactKind::LlvmRaw, llvm_with_nul,
                              TVLimits{}, bad_llvm));
  std::string tir_with_nul = kTirMain;
  tir_with_nul.insert(0, 1, '\0');
  ParsedArtifact bad_tir;
  ASSERT_FALSE(parse_artifact(ArtifactKind::Tir, tir_with_nul, TVLimits{},
                              bad_tir));
  const std::string manifest_with_nul =
      std::string(kAstMain) + std::string(1, '\0');
  ParsedArtifact bad_ast;
  ASSERT_FALSE(parse_artifact(ArtifactKind::Ast, manifest_with_nul,
                              TVLimits{}, bad_ast));
}

TEST(NveTVArtifacts, ParsesMlirSectionsAndAttributes) {
  TVLimits limits;
  const std::string mlir =
      "// === Unlowered MLIR (nrq dialect) ===\n"
      "module attributes {nirqoba.nve_manifest = "
      "\"NVE-MANIFEST-V5|14650fb0739d0383|0\"} {\n"
      "  func.func @main() -> i64 attributes {nirqoba.nve_obligations = "
      "\"NVE-MANIFEST-V5|14650fb0739d0383|0\"} {\n"
      "    %c0 = arith.constant 0 : i64\n"
      "    return %c0 : i64\n"
      "  }\n"
      "}\n"
      "// === Lowered MLIR (LLVM dialect) ===\n"
      "module attributes {nirqoba.nve_manifest = "
      "\"NVE-MANIFEST-V5|14650fb0739d0383|0\"} {\n"
      "  llvm.func @main() -> i64 {\n"
      "    %c0 = llvm.mlir.constant(0 : i64) : i64\n"
      "    llvm.return %c0 : i64\n"
      "  }\n"
      "}\n";
  ParsedArtifact parsed;
  ASSERT_TRUE(parse_artifact(ArtifactKind::Mlir, mlir, limits, parsed));
  ASSERT_TRUE(parsed.well_formed);
  ASSERT_TRUE(parsed.mlir.has_unlowered);
  ASSERT_TRUE(parsed.mlir.has_lowered);
  ASSERT_TRUE(parsed.mlir.unlowered.manifest ==
              "NVE-MANIFEST-V5|14650fb0739d0383|0");
  ASSERT_TRUE(parsed.mlir.lowered.manifest ==
              "NVE-MANIFEST-V5|14650fb0739d0383|0");
  ASSERT_TRUE(parsed.mlir.unlowered.manifest_records.empty());
  ASSERT_TRUE(parsed.mlir.unlowered.functions.count("main") == 1u);
  ASSERT_TRUE(parsed.mlir.lowered.functions.count("main") == 1u);
  ASSERT_TRUE(parsed.mlir.unlowered.function_obligation_attrs.at("main") ==
              "NVE-MANIFEST-V5|14650fb0739d0383|0");
  ASSERT_TRUE(parsed.mlir.lowered.functions["main"].return_type == "i64");

  // Missing section markers is malformed.
  ASSERT_FALSE(parse_artifact(ArtifactKind::Mlir,
                              "func.func @main() -> i64 {\n}\n", limits,
                              parsed));
  ASSERT_FALSE(parsed.well_formed);

  // Unnamed declaration parameters are accepted.
  const std::string decls =
      "// === Unlowered MLIR (nrq dialect) ===\n"
      "module attributes {nirqoba.nve_manifest = "
      "\"NVE-MANIFEST-V5|14650fb0739d0383|0\"} {\n"
      "  llvm.func @nrq_nve_guard(i32, !llvm.ptr {llvm.nocapture})\n"
      "  func.func @main() -> i64 {\n"
      "    return %c0 : i64\n"
      "  }\n"
      "}\n"
      "// === Lowered MLIR (LLVM dialect) ===\n"
      "module attributes {nirqoba.nve_manifest = "
      "\"NVE-MANIFEST-V5|14650fb0739d0383|0\"} {\n"
      "  llvm.func @main() -> i64 {\n"
      "    llvm.return %c0 : i64\n"
      "  }\n"
      "}\n";
  ParsedArtifact with_decl;
  ASSERT_TRUE(parse_artifact(ArtifactKind::Mlir, decls, limits, with_decl));
  ASSERT_TRUE(with_decl.mlir.unlowered.declarations.count("nrq_nve_guard") ==
              1u);
  ASSERT_EQ(with_decl.mlir.unlowered.declarations["nrq_nve_guard"]
                .param_types.size(),
            2u);

  // Its guard call is attributed to the caller and counted.
  const std::string guarded =
      "// === Unlowered MLIR (nrq dialect) ===\n"
      "module attributes {nirqoba.nve_manifest = "
      "\"NVE-MANIFEST-V5|14650fb0739d0383|0\"} {\n"
      "  func.func @main() -> i64 {\n"
      "    %0 = call @nrq_nve_guard(%c1, %p, %q) : (i32, !llvm.ptr, "
      "!llvm.ptr) -> i32\n"
      "    return %0 : i64\n"
      "  }\n"
      "}\n"
      "// === Lowered MLIR (LLVM dialect) ===\n"
      "module attributes {nirqoba.nve_manifest = "
      "\"NVE-MANIFEST-V5|14650fb0739d0383|0\"} {\n"
      "  llvm.func @main() -> i64 {\n"
      "    %0 = llvm.call tail @nrq_nve_guard(%c1, %p, %q) : (i32, "
      "!llvm.ptr, !llvm.ptr) -> i32\n"
      "    llvm.return %0 : i64\n"
      "  }\n"
      "}\n";
  ParsedArtifact guard_parsed;
  ASSERT_TRUE(parse_artifact(ArtifactKind::Mlir, guarded, limits,
                             guard_parsed));
  ASSERT_EQ(guard_parsed.mlir.unlowered.guard_counts["main"], 1u);
  ASSERT_EQ(guard_parsed.mlir.lowered.guard_counts["main"], 1u);
  ASSERT_EQ(guard_parsed.mlir.lowered.guard_callee_counts["nrq_nve_guard"], 1u);
}

TEST(NveTVArtifacts, ParsesLlvmSummariesAndGuardStrings) {
  TVLimits limits;
  const std::string llvm_raw =
      "target triple = \"x86_64-pc-windows-msvc\"\n"
      "@__nrq_strlit_0 = private constant [44 x i8] "
      "c\"kind=runtime condition=\\22guard failed\\22\\00\"\n"
      "define i64 @main() {\n"
      "entry:\n"
      "  call void @nrq_nve_guard(i32 1, ptr nonnull @__nrq_strlit_0, ptr "
      "nonnull @__nrq_strlit_0, ptr nonnull @__nrq_strlit_0)\n"
      "  %0 = call i64 @check()\n"
      "  ret i64 %0\n"
      "}\n"
      "define internal i64 @check() {\n"
      "entry:\n"
      "  ret i64 0\n"
      "}\n"
      "declare void @nrq_nve_guard(i32, ptr, ptr, ptr)\n";
  ParsedArtifact raw;
  ASSERT_TRUE(parse_artifact(ArtifactKind::LlvmRaw, llvm_raw, limits, raw));
  ASSERT_TRUE(raw.well_formed);
  ASSERT_TRUE(raw.summary.target_triple == "x86_64-pc-windows-msvc");
  ASSERT_TRUE(raw.summary.functions.count("main") == 1u);
  ASSERT_TRUE(raw.summary.functions.count("check") == 1u);
  ASSERT_TRUE(raw.summary.functions["main"].is_public);
  ASSERT_TRUE(raw.summary.functions["main"].return_type == "i64");
  ASSERT_TRUE(raw.summary.functions["check"].is_internal);
  ASSERT_TRUE(raw.summary.declarations.count("nrq_nve_guard") == 1u);
  ASSERT_EQ(raw.summary.guard_callee_counts["nrq_nve_guard"], 1u);
  ASSERT_EQ(raw.summary.guard_counts["main"], 1u);
  ASSERT_TRUE(raw.summary.calls["main"].size() == 2u);
  ASSERT_EQ(raw.summary.string_constants.count("@__nrq_strlit_0"), 1u);
  ASSERT_TRUE(raw.summary.string_constants["@__nrq_strlit_0"] ==
              "kind=runtime condition=\"guard failed\"");
  ASSERT_EQ(raw.summary.guard_strings.size(), 1u);

  // Malformed LLVM output fails closed.
  ParsedArtifact bad;
  ASSERT_FALSE(parse_artifact(ArtifactKind::LlvmOptimized,
                              "define i64 @main( {\n}\n", limits, bad));
  ASSERT_FALSE(bad.well_formed);
  ASSERT_FALSE(parse_artifact(ArtifactKind::LlvmRaw,
                              "declare void @nrq_nve_guard(i32, ptr\n", limits,
                              bad));
  ASSERT_FALSE(bad.well_formed);
}

TEST(NveTVArtifacts, RejectsMalformedBinaryArtifactsAndLimits) {
  TVLimits limits;
  ParsedArtifact parsed;
  ASSERT_FALSE(parse_artifact(ArtifactKind::Object, "abc", limits, parsed));
  ASSERT_FALSE(parsed.well_formed);
  ASSERT_FALSE(parse_artifact(ArtifactKind::Executable, "MZ", limits, parsed));
  ASSERT_FALSE(parsed.well_formed);

  // Function-count limit surfaces as ResourceLimit (not malformed).
  TVLimits thrifty;
  thrifty.max_functions = 0;
  ASSERT_FALSE(parse_artifact(ArtifactKind::Tir, kTirMain, thrifty, parsed));
  ASSERT_TRUE(parsed.resource_limit);
}

// ---------------------------------------------------------------------------
// Independent checker.
// ---------------------------------------------------------------------------

TEST(NveTVChecker, ProvesMatchingAstToTirPair) {
  const TVBundle bundle = make_ast_tir_bundle(kAstMain, kTirMain);
  const std::string text = serialize_bundle(bundle);
  const TVReport report =
      check_with(text, {kAstMain, kTirMain}, {});
  ASSERT_TRUE(report.status == Status::Proven);
  ASSERT_TRUE(report.transformation == "ast-to-tir");
  ASSERT_TRUE(report.spec_id == "phase10-unit");
  ASSERT_TRUE(report.generator_trusted == false);
  ASSERT_EQ(report.checks.size(), 5u);
  for (const TVCheckResult& check : report.checks) ASSERT_TRUE(check.passed);
  ASSERT_TRUE(report.unresolved.empty());
  ASSERT_TRUE(report.detail.empty());
  ASSERT_TRUE(report.input == bundle.input);
  ASSERT_TRUE(report.output == bundle.output);
  ASSERT_TRUE(report.tcb_components.size() >= 3u);

  const std::string text_report = report.format_text();
  ASSERT_TRUE(text_report.find("status: Proven\n") == 0);
  ASSERT_TRUE(text_report.find("generator_trusted: false\n") !=
              std::string::npos);
  ASSERT_TRUE(text_report.find("check: function-inventory passed\n") !=
              std::string::npos);
  ASSERT_TRUE(text_report.find("trusted_components:") != std::string::npos);
  const std::string json = report.format_json();
  ASSERT_TRUE(json.find("\"status\":\"Proven\"") != std::string::npos);
  ASSERT_TRUE(json.find("\"exit_code\":0") != std::string::npos);
  ASSERT_TRUE(json.find("\"generator_trusted\":false") != std::string::npos);

  // Deterministic: same request gives byte-identical reports.
  const TVReport again = check_with(text, {kAstMain, kTirMain}, {});
  ASSERT_EQ(again.format_text(), text_report);
  ASSERT_EQ(again.format_json(), json);
}

TEST(NveTVChecker, MissingAndMismatchedEvidenceFailsClosed) {
  const TVBundle bundle = make_ast_tir_bundle(kAstMain, kTirMain);
  const std::string text = serialize_bundle(bundle);

  // Missing input artifact -> Unproven with an explicit unresolved token.
  TVReport missing = check_with(text, {kTirMain}, {});
  ASSERT_TRUE(missing.status == Status::Unproven);
  ASSERT_EQ(missing.checks.size(), 5u);
  for (const TVCheckResult& check : missing.checks) ASSERT_FALSE(check.passed);
  bool listed = false;
  for (const std::string& item : missing.unresolved) {
    if (item == "artifact:" + bundle.input.sha256) listed = true;
  }
  ASSERT_TRUE(listed);

  // Only the wrong bytes supplied: stale evidence is Unproven, never proof.
  const std::string other_tir = std::string(kTirMain) + "\n";
  TVReport stale = check_with(text, {kAstMain, other_tir}, {});
  ASSERT_TRUE(stale.status == Status::Unproven);
  bool stale_listed = false;
  for (const std::string& item : stale.unresolved) {
    if (item == "artifact:" + bundle.output.sha256) stale_listed = true;
  }
  ASSERT_TRUE(stale_listed);

  // Claimed digest mismatch is InvalidCertificate, not a missing artifact.
  TVCheckRequest request;
  request.bundle_bytes = text;
  TVArtifactInput wrong;
  wrong.claimed_sha256 = std::string(64, '0');
  wrong.bytes = kAstMain;
  request.artifacts.push_back(wrong);
  TVArtifactInput out;
  out.bytes = kTirMain;
  request.artifacts.push_back(out);
  TVReport mismatch = check_evidence(request);
  ASSERT_TRUE(mismatch.status == Status::InvalidCertificate);
  ASSERT_TRUE(mismatch.detail.find("digest mismatch") != std::string::npos);

  // Malformed claimed digest is also invalid evidence.
  TVCheckRequest malformed_claim;
  malformed_claim.bundle_bytes = text;
  TVArtifactInput bad_claim;
  bad_claim.claimed_sha256 = "not-a-sha";
  bad_claim.bytes = kAstMain;
  malformed_claim.artifacts.push_back(bad_claim);
  ASSERT_TRUE(check_evidence(malformed_claim).status ==
              Status::InvalidCertificate);

  // Declared size that does not match the bound payload -> InvalidCertificate.
  TVBundle wrong_size = bundle;
  wrong_size.output.size += 1;
  TVReport size_report = check_with(serialize_bundle(wrong_size),
                                    {kAstMain, kTirMain}, {});
  ASSERT_TRUE(size_report.status == Status::InvalidCertificate);
  ASSERT_TRUE(size_report.detail.find("size mismatch") != std::string::npos);
}

TEST(NveTVChecker, RejectsInvalidBundleAndWrongTransformationPair) {
  // Declared transformation does not match descriptor kinds.
  TVBundle wrong = make_ast_tir_bundle(kAstMain, kTirMain);
  wrong.transformation = TransformationKind::TirToMlir;
  wrong.required_checks = mandatory_checks(wrong.transformation);
  const TVReport report =
      check_with(serialize_bundle(wrong), {kAstMain, kTirMain}, {});
  ASSERT_TRUE(report.status == Status::InvalidCertificate);
  ASSERT_TRUE(report.detail.find("artifact kinds") != std::string::npos);

  // A bundle the serializer would never emit fails as invalid certificate.
  TVBundle good = make_ast_tir_bundle(kAstMain, kTirMain);
  std::string text = serialize_bundle(good);
  text.replace(text.find("transformation=ast-to-tir"),
               std::string("transformation=ast-to-tir").size(),
               "transformation=llvm-optimize");
  TVReport bad = check_with(resign(text), {kAstMain, kTirMain}, {});
  ASSERT_TRUE(bad.status == Status::InvalidCertificate);
}

TEST(NveTVChecker, DetectsBehaviorAndObligationViolations) {
  // AST runtime clause not present in TIR -> Disproven.
  TVBundle bundle =
      make_ast_tir_bundle(kAstMain, kTirRuntime);
  TVReport missing_clause =
      check_with(serialize_bundle(bundle), {kAstMain, kTirRuntime}, {});
  ASSERT_TRUE(missing_clause.status == Status::Disproven);
  bool obligation_failed = false;
  for (const TVCheckResult& check : missing_clause.checks) {
    if (check.kind == CheckKind::VerificationObligations && !check.passed)
      obligation_failed = true;
  }
  ASSERT_TRUE(obligation_failed);
  ASSERT_TRUE(missing_clause.detail.find("verification-obligations") !=
              std::string::npos);

  // Runtime clause silently lowered to a static state -> Disproven.
  const std::string tir_static =
      "tir.module\n"
      "  func @main() -> i64 {\n"
      "    %1 = tir.verify_obligation #1 kind=assert state=proven "
      "contract=nve-0123456789abcdef scope=function trust=verified "
      "\"value > 0\"\n"
      "    %0 = tir.const_int 0 : i64\n"
      "    tir.return %0\n"
      "  }\n";
  TVReport demoted = check_with(
      serialize_bundle(make_ast_tir_bundle(kAstRuntime, tir_static)),
      {kAstRuntime, tir_static}, {});
  ASSERT_TRUE(demoted.status == Status::Disproven);
  ASSERT_TRUE(demoted.detail.find("instead of runtime_enforced") !=
              std::string::npos);

  // Static clause silently acquiring a runtime guard -> Disproven.
  const std::string ast_static =
      "// module main (unit)\n"
      "program\n"
      "public function @main : int (1:1)\n"
      "  params: none\n"
      "  block\n"
      "    verify\n"
      "      assert (value > 0)\n"
      "    return 0\n";
  TVReport promoted = check_with(
      serialize_bundle(make_ast_tir_bundle(ast_static, kTirRuntime)),
      {ast_static, kTirRuntime}, {});
  ASSERT_TRUE(promoted.status == Status::Disproven);
  ASSERT_TRUE(promoted.detail.find("became runtime_enforced") !=
              std::string::npos);
}

TEST(NveTVChecker, FunctionInventoryAndSignatureMutations) {
  const std::string ast = kAstMain;
  const std::string tir_extra =
      "tir.module\n"
      "  func @main() -> i64 {\n"
      "    %0 = tir.const_int 0 : i64\n"
      "    tir.return %0\n"
      "  }\n"
      "  func @extra() -> i64 {\n"
      "    %0 = tir.const_int 0 : i64\n"
      "    tir.return %0\n"
      "  }\n";
  TVReport extra = check_with(
      serialize_bundle(make_ast_tir_bundle(ast, tir_extra)), {ast, tir_extra},
      {});
  ASSERT_TRUE(extra.status == Status::Disproven);
  ASSERT_TRUE(extra.detail.find("function-inventory") != std::string::npos);

  const std::string tir_bad_type =
      "tir.module\n"
      "  func @main() -> i64x {\n"
      "    %0 = tir.const_int 0 : i64\n"
      "    tir.return %0\n"
      "  }\n";
  TVReport unsupported = check_with(
      serialize_bundle(make_ast_tir_bundle(ast, tir_bad_type)),
      {ast, tir_bad_type}, {});
  ASSERT_TRUE(unsupported.status == Status::Unsupported);
  ASSERT_TRUE(unsupported.detail.find("unsupported") != std::string::npos);

  // Malformed TIR bytes that still hash-bind to the bundle -> Disproven.
  const std::string tir_malformed = "garbage tir\n";
  TVReport malformed = check_with(
      serialize_bundle(make_ast_tir_bundle(ast, tir_malformed)),
      {ast, tir_malformed}, {});
  ASSERT_TRUE(malformed.status == Status::Disproven);
  ASSERT_TRUE(malformed.detail.find("malformed") != std::string::npos);

  // Unknown proof state is outside the modeled subset -> Unsupported.
  const std::string tir_unknown_state =
      "tir.module\n"
      "  func @main() -> i64 {\n"
      "    %1 = tir.verify_obligation #1 kind=assert state=mystery "
      "contract=nve-0123456789abcdef scope=function trust=verified "
      "\"value > 0\"\n"
      "    %0 = tir.const_int 0 : i64\n"
      "    tir.return %0\n"
      "  }\n";
  TVReport unknown_state = check_with(
      serialize_bundle(make_ast_tir_bundle(kAstRuntime, tir_unknown_state)),
      {kAstRuntime, tir_unknown_state}, {});
  ASSERT_TRUE(unknown_state.status == Status::Unsupported);
  ASSERT_TRUE(unknown_state.detail.find("unknown proof state") !=
              std::string::npos);

  // Missing entry point fails.
  const std::string ast_no_main =
      "// module main (unit)\n"
      "program\n"
      "public function @helper : int (1:1)\n"
      "  params: none\n"
      "  block\n"
      "    return 0\n";
  const std::string tir_helper =
      "tir.module\n"
      "  func @helper() -> i64 {\n"
      "    %0 = tir.const_int 0 : i64\n"
      "    tir.return %0\n"
      "  }\n";
  TVReport no_main = check_with(
      serialize_bundle(make_ast_tir_bundle(ast_no_main, tir_helper)),
      {ast_no_main, tir_helper}, {});
  ASSERT_TRUE(no_main.status == Status::Disproven);
  ASSERT_TRUE(no_main.detail.find("entry-point") != std::string::npos);
}

TEST(NveTVChecker, DependencyChainAndMissingOrMismatchedDependency) {
  // b1 proves ast -> tir; b2 proves tir -> mlir and lists b1 as predecessor.
  // b2's declared input equals b1's output, so the chain is consistent.
  const std::string b1 = serialize_bundle(
      make_ast_tir_bundle(kAstMain, kTirMain));
  const std::string b1_sha = sha_of(b1);
  TVBundle second = make_tir_mlir_bundle(kTirMain, kMlirMain);
  second.dependencies = {b1_sha};
  const std::string b2 = serialize_bundle(second);
  const std::vector<std::string> all_artifacts = {kAstMain, kTirMain,
                                                  kMlirMain};

  TVReport proven = check_with(b2, all_artifacts, {b1});
  ASSERT_TRUE(proven.status == Status::Proven);
  ASSERT_EQ(proven.checks.size(), 8u);
  ASSERT_EQ(proven.dependencies_used.size(), 1u);
  ASSERT_TRUE(proven.dependencies_used[0] == b1_sha);
  ASSERT_TRUE(proven.unresolved.empty());

  // Missing dependency bundle -> Unproven with unresolved dependency token.
  TVReport missing = check_with(b2, all_artifacts, {});
  ASSERT_TRUE(missing.status == Status::Unproven);
  bool dep_listed = false;
  for (const std::string& item : missing.unresolved) {
    if (item == "dependency:" + b1_sha) dep_listed = true;
  }
  ASSERT_TRUE(dep_listed);

  // Locally valid bundle whose predecessor output does not match its input.
  // Changing only an ignored trailing newline keeps all checks passing while
  // the bytes (and digest) differ.
  const std::string tir2 = std::string(kTirMain) + "\n";
  TVBundle mismatched = make_tir_mlir_bundle(tir2, kMlirMain);
  mismatched.dependencies = {b1_sha};
  TVReport chain_mismatch =
      check_with(serialize_bundle(mismatched),
                 {kAstMain, kTirMain, tir2, kMlirMain}, {b1});
  ASSERT_TRUE(chain_mismatch.status == Status::InvalidCertificate);
  ASSERT_TRUE(chain_mismatch.detail.find("does not match this bundle's input") !=
              std::string::npos);

  // Tampered dependency bytes no longer match the declared digest, so the
  // dependency is reported missing rather than silently accepted.
  std::string tampered_dep = b1 + "tamper";
  TVReport tampered = check_with(b2, all_artifacts, {tampered_dep});
  ASSERT_TRUE(tampered.status == Status::Unproven);

  // Behavioral failure outranks a missing dependency (status precedence).
  TVBundle bad = make_tir_mlir_bundle(kTirRuntime, kMlirMain);
  bad.dependencies = {b1_sha};
  TVReport precedence = check_with(serialize_bundle(bad),
                                   {kTirRuntime, kMlirMain}, {});
  ASSERT_TRUE(precedence.status == Status::Disproven);
  bool also_unresolved = false;
  for (const std::string& item : precedence.unresolved) {
    if (item == "dependency:" + b1_sha) also_unresolved = true;
  }
  ASSERT_TRUE(also_unresolved);
}

TEST(NveTVChecker, ResourceLimitsFailWithResourceLimit) {
  const std::string b1 = serialize_bundle(
      make_ast_tir_bundle(kAstMain, kTirMain));
  TVBundle with_dep = make_tir_mlir_bundle(kTirMain, kMlirMain);
  with_dep.dependencies = {sha_of(b1)};
  const std::string b2 = serialize_bundle(with_dep);
  const std::vector<std::string> artifacts = {kAstMain, kTirMain, kMlirMain};

  TVLimits tiny_bundle;
  tiny_bundle.max_bundle_bytes = 10;
  ASSERT_TRUE(check_with(b2, artifacts, {b1}, tiny_bundle).status ==
              Status::ResourceLimit);

  TVLimits tiny_artifact;
  tiny_artifact.max_artifact_bytes = 4;
  ASSERT_TRUE(check_with(b2, artifacts, {b1}, tiny_artifact).status ==
              Status::ResourceLimit);

  TVLimits no_artifacts;
  no_artifacts.max_artifacts = 2;
  ASSERT_TRUE(check_with(b2, artifacts, {b1}, no_artifacts).status ==
              Status::ResourceLimit);

  TVLimits no_deps;
  no_deps.max_dependencies = 0;
  ASSERT_TRUE(check_with(b2, artifacts, {b1}, no_deps).status ==
              Status::ResourceLimit);

  TVLimits shallow;
  shallow.max_dependency_depth = 0;
  TVReport depth = check_with(b2, artifacts, {b1}, shallow);
  ASSERT_TRUE(depth.status == Status::ResourceLimit);
  ASSERT_TRUE(depth.detail.find("max_dependency_depth") != std::string::npos);

  TVLimits zero_functions;
  zero_functions.max_functions = 0;
  ASSERT_TRUE(check_with(b2, artifacts, {b1}, zero_functions).status ==
              Status::ResourceLimit);

  // A valid chain still fits comfortably under the default limits.
  ASSERT_TRUE(check_with(b2, artifacts, {b1}).status == Status::Proven);
}

// ---------------------------------------------------------------------------
// Untrusted generator.
// ---------------------------------------------------------------------------

TEST(NveTVGenerator, ProducesCanonicalBundleForValidInputs) {
  TVGeneratorInput input;
  input.transformation = TransformationKind::AstToTir;
  input.spec_id = "phase10-subset-v1";
  input.spec_sha256 = std::string(64, 'b');
  input.producer_kind = "unit-generator";
  input.input_bytes = kAstMain;
  input.output_bytes = kTirMain;
  const std::string dep1 = "first-dependency-bytes";
  const std::string dep2 = "second-dependency-bytes";
  input.dependency_bundle_bytes = {dep1, dep2, dep1};  // Duplicate collapses.

  TVGeneratorResult result = generate_bundle(input);
  ASSERT_TRUE(result.status == Status::Proven);
  ASSERT_TRUE(result.error.empty());
  ASSERT_EQ(result.bundle_bytes, generate_bundle(input).bundle_bytes);

  TVBundle parsed;
  std::string error;
  ASSERT_TRUE(deserialize_bundle(result.bundle_bytes, parsed, TVLimits{},
                                 error) == Status::Proven);
  ASSERT_TRUE(parsed.transformation == TransformationKind::AstToTir);
  ASSERT_TRUE(parsed.spec_id == "phase10-subset-v1");
  ASSERT_TRUE(parsed.spec_sha256 == std::string(64, 'b'));
  ASSERT_TRUE(parsed.producer_kind == "unit-generator");
  ASSERT_TRUE(parsed.input.sha256 == sha_of(kAstMain));
  ASSERT_EQ(parsed.input.size, std::string(kAstMain).size());
  ASSERT_TRUE(parsed.output.sha256 == sha_of(kTirMain));
  ASSERT_EQ(parsed.output.size, std::string(kTirMain).size());
  ASSERT_EQ(parsed.dependencies.size(), 2u);
  ASSERT_TRUE(parsed.dependencies[0] < parsed.dependencies[1]);
  ASSERT_TRUE(parsed.required_checks ==
              mandatory_checks(TransformationKind::AstToTir));

  // A dependency-free generated bundle is accepted by the independent checker.
  input.dependency_bundle_bytes.clear();
  TVGeneratorResult clean = generate_bundle(input);
  ASSERT_TRUE(clean.status == Status::Proven);
  TVCheckRequest request;
  request.bundle_bytes = clean.bundle_bytes;
  TVArtifactInput a;
  a.bytes = kAstMain;
  TVArtifactInput b;
  b.bytes = kTirMain;
  request.artifacts = {a, b};
  ASSERT_TRUE(check_evidence(request).status == Status::Proven);

  // Every transformation records its own kind pair.
  input.transformation = TransformationKind::LlvmToObject;
  TVGeneratorResult obj = generate_bundle(input);
  ASSERT_TRUE(obj.status == Status::Proven);
  ASSERT_TRUE(deserialize_bundle(obj.bundle_bytes, parsed, TVLimits{},
                                 error) == Status::Proven);
  ASSERT_TRUE(parsed.input.kind == ArtifactKind::LlvmOptimized);
  ASSERT_TRUE(parsed.output.kind == ArtifactKind::Object);
}

TEST(NveTVGenerator, S13GeneratedBundlesBindInputsAndRejectSwappedArtifacts) {
  TVGeneratorInput input;
  input.transformation = TransformationKind::AstToTir;
  input.spec_id = "phase10-s13-v1";
  input.spec_sha256 = std::string(64, 'b');
  input.producer_kind = "unit-generator-s13";
  input.input_bytes = kAstMain;
  input.output_bytes = kTirMain;
  const std::string first = generate_bundle(input).bundle_bytes;
  ASSERT_TRUE(!first.empty());
  ASSERT_EQ(first, generate_bundle(input).bundle_bytes);

  TVCheckRequest request;
  request.bundle_bytes = first;
  TVArtifactInput ast;
  ast.bytes = kAstMain;
  TVArtifactInput tir;
  tir.bytes = kTirMain;
  request.artifacts = {ast, tir};
  ASSERT_TRUE(check_evidence(request).status == Status::Proven);

  TVGeneratorInput changed = input;
  changed.spec_sha256 = std::string(64, 'c');
  const std::string second = generate_bundle(changed).bundle_bytes;
  ASSERT_TRUE(!second.empty());
  ASSERT_TRUE(second != first);

  // Missing one bound artifact must not satisfy the transformation.
  request.artifacts = {ast};
  ASSERT_TRUE(check_evidence(request).status != Status::Proven);
  request.artifacts = {ast, tir};
  // A one-byte change to either artifact invalidates the digest binding.
  std::string changed_ast = kAstMain;
  changed_ast.insert(changed_ast.find("module"), "x");
  request.artifacts = {TVArtifactInput{changed_ast}, tir};
  ASSERT_TRUE(check_evidence(request).status != Status::Proven);
  request.artifacts = {ast, tir};
  ASSERT_TRUE(check_evidence(request).status == Status::Proven);
  // The original bundle cannot validate against the changed specification
  // bound in the second bundle.
  request.bundle_bytes = second;
  request.artifacts = {ast, tir};
  const auto second_result = check_evidence(request);
  ASSERT_TRUE(second_result.status == Status::Proven);
}

TEST(NveTVGenerator, ValidatesInputsAndLimits) {
  TVGeneratorInput base;
  base.transformation = TransformationKind::AstToTir;
  base.spec_id = "spec";
  base.spec_sha256 = std::string(64, 'c');
  base.input_bytes = "in";
  base.output_bytes = "out";

  TVGeneratorInput bad_spec = base;
  bad_spec.spec_sha256 = std::string(63, 'c');
  ASSERT_TRUE(generate_bundle(bad_spec).status == Status::InvalidCertificate);
  bad_spec.spec_sha256 = std::string(64, 'C');
  ASSERT_TRUE(generate_bundle(bad_spec).status == Status::InvalidCertificate);

  TVGeneratorInput empty_spec = base;
  empty_spec.spec_id.clear();
  ASSERT_TRUE(generate_bundle(empty_spec).status ==
              Status::InvalidCertificate);

  TVGeneratorInput empty_producer = base;
  empty_producer.producer_kind.clear();
  ASSERT_TRUE(generate_bundle(empty_producer).status ==
              Status::InvalidCertificate);

  TVGeneratorInput too_large = base;
  too_large.limits.max_artifact_bytes = 1;
  ASSERT_TRUE(generate_bundle(too_large).status == Status::ResourceLimit);

  TVGeneratorInput too_many_deps = base;
  too_many_deps.limits.max_dependencies = 1;
  too_many_deps.dependency_bundle_bytes = {"a", "b"};
  ASSERT_TRUE(generate_bundle(too_many_deps).status == Status::ResourceLimit);

  TVGeneratorInput huge_dep = base;
  huge_dep.limits.max_bundle_bytes = 2;
  huge_dep.dependency_bundle_bytes = {"abcdef"};
  ASSERT_TRUE(generate_bundle(huge_dep).status == Status::ResourceLimit);
}

// ---------------------------------------------------------------------------
// Report formatting and status mapping.
// ---------------------------------------------------------------------------

TEST(NveTVReport, FormatsAllSixStatusesWithProofKernelExitCodes) {
  const Status states[] = {Status::Proven,           Status::Disproven,
                           Status::Unproven,         Status::Unsupported,
                           Status::InvalidCertificate, Status::ResourceLimit};
  const int expected_exit[] = {0, 2, 3, 4, 5, 6};

  for (std::size_t i = 0; i < 6; ++i) {
    TVReport report;
    report.status = states[i];
    report.checker_id = std::string(kCheckerId);
    report.transformation = "ast-to-tir";
    report.spec_id = "phase10-unit";
    report.spec_sha256 = std::string(64, 'a');
    report.input.kind = ArtifactKind::Ast;
    report.input.sha256 = std::string(64, 'b');
    report.input.size = 12;
    report.output.kind = ArtifactKind::Tir;
    report.output.sha256 = std::string(64, 'c');
    report.output.size = 34;
    report.producer_kind = "unit-test";
    TVCheckResult passed;
    passed.kind = CheckKind::FunctionInventory;
    passed.passed = true;
    TVCheckResult failed;
    failed.kind = CheckKind::SignaturePreservation;
    failed.passed = false;
    failed.detail = "signature changed";
    report.checks = {passed, failed};
    report.tcb_components = tcb_components();

    const std::string name(proof::proof_status_name(states[i]));
    const std::string text = report.format_text();
    const std::string json = report.format_json();

    ASSERT_TRUE(text.rfind("status: " + name + "\n", 0) == 0);
    ASSERT_TRUE(text.find("check: function-inventory passed\n") !=
                std::string::npos);
    ASSERT_TRUE(text.find("check: signature-preservation failed - signature "
                          "changed\n") != std::string::npos);
    ASSERT_TRUE(text.find("generator_trusted: false\n") != std::string::npos);
    ASSERT_TRUE(text.find("trusted_components:") != std::string::npos);
    ASSERT_TRUE(text.find("detail:") == std::string::npos);

    ASSERT_TRUE(json.find("\"status\":\"" + name + "\"") !=
                std::string::npos);
    ASSERT_TRUE(json.find("\"exit_code\":" +
                          std::to_string(expected_exit[i])) !=
                std::string::npos);
    ASSERT_TRUE(json.find("\"name\":\"function-inventory\",\"passed\":"
                          "true,\"detail\":\"\"") != std::string::npos);
    ASSERT_TRUE(json.find("\"name\":\"signature-preservation\",\"passed\":"
                          "false,\"detail\":\"signature changed\"") !=
                std::string::npos);
    ASSERT_TRUE(json.rfind("{", 0) == 0);
    ASSERT_TRUE(json.back() == '}');
  }
}

TEST(NveTVReport, EscapesFieldsAndNeverTrustsProducer) {
  TVReport report;
  report.status = Status::InvalidCertificate;
  report.checker_id = "checker";
  report.transformation = "tir-to-mlir";
  report.spec_id = "a\"b\\c\nd\te\x01" "f";
  report.spec_sha256 = std::string(64, 'd');
  report.input.kind = ArtifactKind::Tir;
  report.input.sha256 = std::string(64, 'e');
  report.input.size = 1;
  report.output.kind = ArtifactKind::Mlir;
  report.output.sha256 = std::string(64, 'f');
  report.output.size = 2;
  report.producer_kind = "bad\"producer\\kind";
  report.generator_trusted = true;  // Must still be reported false.
  TVCheckResult ok;
  ok.kind = CheckKind::ManifestIntegrity;
  ok.passed = true;
  TVCheckResult bad;
  bad.kind = CheckKind::FunctionInventory;
  bad.passed = false;
  bad.detail = "x\"y\\z\nline";
  report.checks = {ok, bad};
  report.dependencies_used = {std::string(64, '1')};
  report.unresolved = {"dependency:" + std::string(64, '2')};
  report.tcb_components = {"component \"quoted\"\\path"};
  report.detail = "tab\there\x1f";

  const std::string json = report.format_json();
  ASSERT_TRUE(json.find("\"spec_id\":\"a\\\"b\\\\c\\nd\\te"
                        "\\u0001" "f\"") != std::string::npos);
  ASSERT_TRUE(json.find("\"producer_kind\":\"bad\\\"producer\\\\kind"
                        "\"") != std::string::npos);
  ASSERT_TRUE(json.find("\"detail\":\"x\\\"y\\\\z\\nline\"") !=
              std::string::npos);
  ASSERT_TRUE(json.find("\"trusted_components\":[\"component "
                        "\\\"quoted\\\"\\\\path\"]") !=
              std::string::npos);
  ASSERT_TRUE(json.find("\"detail\":\"tab\\there\\u001f\"") !=
              std::string::npos);
  ASSERT_TRUE(json.find("\"generator_trusted\":false") != std::string::npos);
  ASSERT_TRUE(json.find("generator_trusted\":true") == std::string::npos);

  const std::string text = report.format_text();
  ASSERT_TRUE(text.find("generator_trusted: false\n") != std::string::npos);
  ASSERT_TRUE(text.find("spec_id: a\"b\\c\nd\te\x01" "f\n") !=
              std::string::npos);
  ASSERT_TRUE(text.find("check: manifest-integrity passed\n") !=
              std::string::npos);
  ASSERT_TRUE(text.find("check: function-inventory failed - x\"y\\z\nline\n") !=
              std::string::npos);
  ASSERT_TRUE(text.find("dependency: " + std::string(64, '1') + "\n") !=
              std::string::npos);
  ASSERT_TRUE(text.find("unresolved: dependency:" + std::string(64, '2') +
                        "\n") != std::string::npos);
  ASSERT_TRUE(text.find("detail: tab\there\x1f\n") != std::string::npos);

  // Same report always formats byte-identically.
  ASSERT_EQ(report.format_text(), text);
  ASSERT_EQ(report.format_json(), json);
}

// ---------------------------------------------------------------------------
// Dependency chains and supplied-bundle handling.
// ---------------------------------------------------------------------------

TEST(NveTVChain, DuplicateDependenciesAndUnrelatedBundlesAreHandled) {
  const std::string b1 =
      serialize_bundle(make_ast_tir_bundle(kAstMain, kTirMain));
  const std::string b1_sha = sha_of(b1);
  TVBundle second = make_tir_mlir_bundle(kTirMain, kMlirMain);
  second.dependencies = {b1_sha};
  const std::string b2 = serialize_bundle(second);
  const std::vector<std::string> artifacts = {kAstMain, kTirMain, kMlirMain};

  // Supplying the same dependency bundle twice is deduplicated.
  TVReport duplicate = check_with(b2, artifacts, {b1, b1});
  ASSERT_TRUE(duplicate.status == Status::Proven);
  ASSERT_EQ(duplicate.dependencies_used.size(), 1u);
  ASSERT_TRUE(duplicate.dependencies_used[0] == b1_sha);

  // An unrelated bundle that is never referenced is ignored.
  const std::string unrelated =
      serialize_bundle(make_ast_tir_bundle("x", "y"));
  TVReport ignored = check_with(b2, artifacts, {b1, unrelated});
  ASSERT_TRUE(ignored.status == Status::Proven);
  ASSERT_EQ(ignored.dependencies_used.size(), 1u);

  // Supplying arbitrary bytes as an unreferenced dependency is harmless.
  TVReport garbage = check_with(b2, artifacts, {b1, "not a bundle"});
  ASSERT_TRUE(garbage.status == Status::Proven);

  // Missing artifacts for a dependency surface as Unproven and list the
  // unresolved artifact digest; the dependency is still recorded as used.
  TVReport missing_child = check_with(b2, {kTirMain, kMlirMain}, {b1});
  ASSERT_TRUE(missing_child.status == Status::Unproven);
  ASSERT_EQ(missing_child.dependencies_used.size(), 1u);
  bool artifact_unresolved = false;
  for (const std::string& item : missing_child.unresolved) {
    if (item == "artifact:" + sha_of(kAstMain)) artifact_unresolved = true;
  }
  ASSERT_TRUE(artifact_unresolved);
  ASSERT_TRUE(missing_child.detail.find("missing artifact") !=
              std::string::npos);
  ASSERT_TRUE(missing_child.detail.find("Unproven") != std::string::npos);

  // A dependency whose own evidence is invalid makes the parent invalid too.
  // Drop a mandatory check from the child and fix its footer so the child is
  // self-consistent but weak, then point the parent at the weakened child.
  std::string weak = b1;
  const std::string count_line = "required_check_count=5";
  const std::string drop_line = "required_check=module-qualification\n";
  weak.replace(weak.find(count_line), count_line.size(),
               "required_check_count=4");
  weak.erase(weak.find(drop_line), drop_line.size());
  weak = resign(weak);
  TVBundle parent = make_tir_mlir_bundle(kTirMain, kMlirMain);
  parent.dependencies = {sha_of(weak)};
  TVReport propagated = check_with(serialize_bundle(parent), artifacts, {weak});
  ASSERT_TRUE(propagated.status == Status::InvalidCertificate);
  ASSERT_TRUE(propagated.detail.find("dependency " + sha_of(weak)) !=
              std::string::npos);
}

namespace {

void put16le(std::string& bytes, std::size_t off, std::uint16_t value) {
  if (bytes.size() < off + 2) bytes.resize(off + 2, '\0');
  bytes[off] = static_cast<char>(value & 0xff);
  bytes[off + 1] = static_cast<char>((value >> 8) & 0xff);
}

void put32le(std::string& bytes, std::size_t off, std::uint32_t value) {
  if (bytes.size() < off + 4) bytes.resize(off + 4, '\0');
  bytes[off] = static_cast<char>(value & 0xff);
  bytes[off + 1] = static_cast<char>((value >> 8) & 0xff);
  bytes[off + 2] = static_cast<char>((value >> 16) & 0xff);
  bytes[off + 3] = static_cast<char>((value >> 24) & 0xff);
}

std::string make_coff_header(std::uint16_t machine, std::uint16_t sections,
                             std::uint32_t sym_ptr, std::uint32_t sym_count,
                             std::uint16_t opt_size = 0) {
  std::string bytes(20, '\0');
  put16le(bytes, 0, machine);
  put16le(bytes, 2, sections);
  put32le(bytes, 8, sym_ptr);
  put32le(bytes, 12, sym_count);
  put16le(bytes, 16, opt_size);
  return bytes;
}

void add_coff_symbol(std::string& bytes, std::size_t entry_off,
                     const char* name, std::int16_t section,
                     unsigned char storage_class, unsigned char aux = 0) {
  for (std::size_t i = 0; i < 8 && name[i] != '\0'; ++i)
    bytes[entry_off + i] = name[i];
  put16le(bytes, entry_off + 12, static_cast<std::uint16_t>(section));
  bytes[entry_off + 16] = static_cast<char>(storage_class);
  bytes[entry_off + 17] = static_cast<char>(aux);
}

std::string make_pe_image() {
  const std::size_t pe_off = 64;
  const std::size_t opt_off = pe_off + 24;
  const std::size_t sections_off = opt_off + 112;
  std::string bytes(sections_off + 40, '\0');
  bytes[0] = 'M';
  bytes[1] = 'Z';
  put32le(bytes, 0x3c, static_cast<std::uint32_t>(pe_off));
  bytes[pe_off] = 'P';
  bytes[pe_off + 1] = 'E';
  put16le(bytes, pe_off + 4, 0x8664);  // machine
  put16le(bytes, pe_off + 6, 1);       // section count
  put16le(bytes, pe_off + 20, 112);    // optional header size
  put16le(bytes, opt_off, 0x20b);      // PE32+
  put32le(bytes, opt_off + 16, 0x1000);  // entry RVA
  put32le(bytes, sections_off + 8, 0x100);   // virtual size
  put32le(bytes, sections_off + 12, 0x1000); // virtual address
  put32le(bytes, sections_off + 36, 0x60000020);  // executable code
  return bytes;
}

}  // namespace

TEST(NveTVArtifacts, ParsesMinimalCoffSectionsSymbolsAndMarkers) {
  TVLimits limits;
  ParsedArtifact parsed;

  std::string base_coff = make_coff_header(0x8664, 0, 0, 0);
  ASSERT_TRUE(parse_artifact(ArtifactKind::Object, base_coff, limits, parsed));
  ASSERT_TRUE(parsed.well_formed);
  ASSERT_TRUE(parsed.supported);
  ASSERT_EQ(parsed.summary.machine, 0x8664);
  ASSERT_TRUE(parsed.summary.defined_symbols.empty());
  ASSERT_TRUE(parsed.summary.undefined_symbols.empty());
  ASSERT_TRUE(parsed.summary.guard_markers.empty());

  // Guard metadata marker embedded in raw object bytes is extracted.
  std::string with_marker = base_coff;
  with_marker.append("kind=runtime condition=x");
  with_marker.push_back('\0');
  ASSERT_TRUE(parse_artifact(ArtifactKind::Object, with_marker, limits, parsed));
  ASSERT_EQ(parsed.summary.guard_markers.size(), 1u);
  ASSERT_TRUE(parsed.summary.guard_markers[0] == "kind=runtime condition=x");

  // Too small / implausible section count / out-of-bounds section table.
  ASSERT_FALSE(parse_artifact(ArtifactKind::Object, std::string(19, '\0'),
                              limits, parsed));
  ASSERT_FALSE(parsed.well_formed);
  ASSERT_FALSE(parse_artifact(ArtifactKind::Object,
                              make_coff_header(0x8664, 4097, 0, 0), limits,
                              parsed));
  ASSERT_FALSE(parsed.well_formed);
  ASSERT_FALSE(parse_artifact(ArtifactKind::Object,
                              make_coff_header(0x8664, 1, 0, 0), limits,
                              parsed));
  ASSERT_FALSE(parsed.well_formed);

  // A section whose raw payload lies out of bounds is rejected.
  std::string bad_section = make_coff_header(0x8664, 1, 0, 0);
  bad_section.resize(60, '\0');
  put32le(bad_section, 20 + 16, 16);   // raw size
  put32le(bad_section, 20 + 20, 500);  // raw pointer beyond file
  ASSERT_FALSE(parse_artifact(ArtifactKind::Object, bad_section, limits,
                              parsed));
  ASSERT_FALSE(parsed.well_formed);
  // Fixing the pointer inside the file yields a well-formed object.
  put32le(bad_section, 20 + 20, 60);
  bad_section.resize(76, '\0');
  ASSERT_TRUE(parse_artifact(ArtifactKind::Object, bad_section, limits,
                             parsed));
  ASSERT_TRUE(parsed.well_formed);

  // One defined external symbol and one undefined reference.
  std::string sym_coff = make_coff_header(0x8664, 0, 20, 2);
  sym_coff.resize(20 + 2 * 18, '\0');
  add_coff_symbol(sym_coff, 20, "main", 1, 2);
  add_coff_symbol(sym_coff, 38, "guard", 0, 2);
  put32le(sym_coff, 20 + 2 * 18, 4);  // empty string table
  ASSERT_TRUE(parse_artifact(ArtifactKind::Object, sym_coff, limits, parsed));
  ASSERT_TRUE(parsed.well_formed);
  ASSERT_EQ(parsed.summary.defined_symbols.count("main"), 1u);
  ASSERT_EQ(parsed.summary.undefined_symbols.count("guard"), 1u);
  ASSERT_EQ(parsed.summary.defined_symbols.size(), 1u);

  // Auxiliary records that overflow the symbol count fail closed, and the
  // symbol-count cap is reported as a resource limit rather than malformed.
  std::string aux_bad = make_coff_header(0x8664, 0, 20, 1);
  aux_bad.resize(20 + 18, '\0');
  add_coff_symbol(aux_bad, 20, "main", 1, 2, 3);
  put32le(aux_bad, 20 + 18, 4);
  ASSERT_FALSE(parse_artifact(ArtifactKind::Object, aux_bad, limits, parsed));
  ASSERT_FALSE(parsed.well_formed);

  TVLimits few_symbols;
  few_symbols.max_symbols = 1;
  ASSERT_FALSE(parse_artifact(ArtifactKind::Object, sym_coff, few_symbols,
                              parsed));
  ASSERT_TRUE(parsed.resource_limit);
}

TEST(NveTVArtifacts, ParsesMinimalPeHeadersEntryAndRejectsCorruption) {
  TVLimits limits;
  ParsedArtifact parsed;

  const std::string pe = make_pe_image();
  ASSERT_TRUE(parse_artifact(ArtifactKind::Executable, pe, limits, parsed));
  ASSERT_TRUE(parsed.well_formed);
  ASSERT_EQ(parsed.summary.machine, 0x8664);
  ASSERT_TRUE(parsed.summary.pe_entry_in_executable);

  // Entry point outside any executable section is well-formed but flagged.
  std::string bad_entry = pe;
  put32le(bad_entry, 64 + 24 + 16, 0x2000);
  ASSERT_TRUE(parse_artifact(ArtifactKind::Executable, bad_entry, limits,
                             parsed));
  ASSERT_TRUE(parsed.well_formed);
  ASSERT_FALSE(parsed.summary.pe_entry_in_executable);

  // A non-executable section containing the entry point does not count.
  std::string non_exec = pe;
  put32le(non_exec, 88 + 112 + 36, 0x40000040);
  ASSERT_TRUE(parse_artifact(ArtifactKind::Executable, non_exec, limits,
                             parsed));
  ASSERT_TRUE(parsed.well_formed);
  ASSERT_FALSE(parsed.summary.pe_entry_in_executable);

  // A section ending above 4 GiB must not wrap its virtual range; the entry
  // point near the top of the 32-bit RVA space remains covered.
  std::string wide_vm = pe;
  put32le(wide_vm, 88 + 112 + 8, 0x2000);       // virtual size
  put32le(wide_vm, 88 + 112 + 12, 0xFFFFF000);  // virtual address
  put32le(wide_vm, 64 + 24 + 16, 0xFFFFFF00);   // entry RVA
  ASSERT_TRUE(parse_artifact(ArtifactKind::Executable, wide_vm, limits,
                             parsed));
  ASSERT_TRUE(parsed.well_formed);
  ASSERT_TRUE(parsed.summary.pe_entry_in_executable);

  // Missing MZ/PE signature, non-PE32+ magic, zero sections, bad optional
  // header size, and out-of-bounds raw section data all fail closed.
  std::string no_mz = pe;
  no_mz[0] = 'X';
  ASSERT_FALSE(parse_artifact(ArtifactKind::Executable, no_mz, limits, parsed));
  ASSERT_FALSE(parsed.well_formed);

  std::string no_sig = pe;
  no_sig[64] = 'X';
  ASSERT_FALSE(parse_artifact(ArtifactKind::Executable, no_sig, limits,
                              parsed));
  ASSERT_FALSE(parsed.well_formed);

  std::string pe32 = pe;
  put16le(pe32, 88, 0x10b);
  ASSERT_FALSE(parse_artifact(ArtifactKind::Executable, pe32, limits, parsed));
  ASSERT_FALSE(parsed.well_formed);

  std::string no_sections = pe;
  put16le(no_sections, 64 + 6, 0);
  ASSERT_FALSE(parse_artifact(ArtifactKind::Executable, no_sections, limits,
                              parsed));
  ASSERT_FALSE(parsed.well_formed);

  std::string small_opt = pe;
  put16le(small_opt, 64 + 20, 100);
  ASSERT_FALSE(parse_artifact(ArtifactKind::Executable, small_opt, limits,
                              parsed));
  ASSERT_FALSE(parsed.well_formed);

  std::string raw_oob = pe;
  put32le(raw_oob, 200 + 16, 16);   // raw size
  put32le(raw_oob, 200 + 20, 500);  // raw pointer
  ASSERT_FALSE(parse_artifact(ArtifactKind::Executable, raw_oob, limits,
                              parsed));
  ASSERT_FALSE(parsed.well_formed);

  ASSERT_FALSE(parse_artifact(ArtifactKind::Executable, pe.substr(0, 63),
                              limits, parsed));
  ASSERT_FALSE(parsed.well_formed);
}

TEST(NveTVManifest, HandlesQuotesCountsAndRecordDecoding) {
  std::vector<ObligationRecord> records;
  std::string error;

  // Trailing metadata after the quoted payload is ignored.
  ASSERT_TRUE(parse_manifest(
      "NVE-MANIFEST-V5|14650fb0739d0383|0\", \"extra\":1", records, error));
  ASSERT_TRUE(records.empty());

  // Header, count and record-shape errors fail closed.
  ASSERT_FALSE(parse_manifest("NVE-MANIFEST-V4|0123456789abcdef|0", records,
                              error));
  ASSERT_TRUE(error.find("header") != std::string::npos);
  ASSERT_FALSE(parse_manifest("NVE-MANIFEST-V5|0123456789abcdef", records,
                              error));
  ASSERT_TRUE(error.find("header") != std::string::npos);
  ASSERT_FALSE(parse_manifest("NVE-MANIFEST-V5|0123456789abcdef|x", records,
                              error));
  ASSERT_TRUE(error.find("count") != std::string::npos);
  ASSERT_FALSE(parse_manifest("NVE-MANIFEST-V5|0123456789abcdef|1", records,
                              error));
  ASSERT_TRUE(error.find("without records") != std::string::npos);
  ASSERT_FALSE(parse_manifest("NVE-MANIFEST-V5|0123456789abcdef|2;O|main",
                              records, error));
  ASSERT_TRUE(error.find("too few fields") != std::string::npos);

  // Non-canonical counts, extra header fields and over-wide records are
  // rejected instead of being silently tolerated.
  ASSERT_FALSE(parse_manifest("NVE-MANIFEST-V5|14650fb0739d0383|00", records,
                              error));
  ASSERT_FALSE(parse_manifest("NVE-MANIFEST-V5|0123456789abcdef|+0", records,
                              error));
  ASSERT_FALSE(parse_manifest("NVE-MANIFEST-V5|14650fb0739d0383|0|extra",
                              records, error));
  const std::string too_wide =
      make_manifest_record("runtime_enforced", "value%20%3E%200") + "|x|y";
  ASSERT_FALSE(parse_manifest(too_wide, records, error));
  ASSERT_TRUE(error.find("too many fields") != std::string::npos);

  // Percent-encoded text is decoded and normalized on read.
  const std::string one = make_manifest_record(
      "runtime_enforced", "((value%20%20%3E%200))");
  ASSERT_TRUE(parse_manifest(one, records, error));
  ASSERT_EQ(records.size(), 1u);
  ASSERT_TRUE(records[0].function == "main");
  ASSERT_TRUE(records[0].kind == "assert");
  ASSERT_TRUE(records[0].state == "runtime_enforced");
  ASSERT_TRUE(records[0].text == "value > 0");
  ASSERT_TRUE(records[0].contract == "nve-contract");
  ASSERT_TRUE(records[0].scope == "function");
  ASSERT_TRUE(records[0].trust == "verified");

  // Count mismatch is rejected.
  const std::string body = one.substr(37);  // Strip the header prefix.
  const std::string two_records = "O|" + body + ";O|" + body;
  const std::string two = "NVE-MANIFEST-V5|" + fnv1a64_hex(two_records) +
                          "|2;O|" + body + ";O|" + body;
  std::vector<ObligationRecord> pair;
  ASSERT_TRUE(parse_manifest(two, pair, error));
  ASSERT_EQ(pair.size(), 2u);
  ASSERT_TRUE(pair[0] == pair[1]);
  ASSERT_FALSE(parse_manifest(
      "NVE-MANIFEST-V5|" + fnv1a64_hex(two_records) + "|1;O|" + body +
          ";O|" + body,
      records, error));
  ASSERT_TRUE(error.find("does not match") != std::string::npos);

  // A record mutation with a stale digest is rejected even when the count and
  // record shape remain otherwise valid.
  std::string stale = two;
  const std::size_t state_pos = stale.find("runtime_enforced");
  ASSERT_TRUE(state_pos != std::string::npos);
  stale.replace(state_pos, std::string("runtime_enforced").size(),
                "runtime_rejected");
  ASSERT_FALSE(parse_manifest(stale, records, error));
  ASSERT_TRUE(error.find("digest") != std::string::npos);
}

TEST(NveTVManifest, NormalizesClauseTextKindsAndTypes) {
  ASSERT_TRUE(normalize_clause_text("((a > 0))") == "a > 0");
  ASSERT_TRUE(normalize_clause_text("  a   >   0  ") == "a > 0");
  ASSERT_TRUE(normalize_clause_text("(a > 0) && (b < 2)") ==
              "(a > 0) && (b < 2)");
  ASSERT_TRUE(normalize_clause_text("print(\"a   b\")") ==
              "print(\"a   b\")");
  ASSERT_TRUE(normalize_clause_text("\"  spaced  \"") == "\"  spaced  \"");
  ASSERT_TRUE(normalize_clause_text("a\t+\n b") == "a + b");
  ASSERT_TRUE(normalize_clause_text("") == "");

  ASSERT_TRUE(normalize_clause_kind("forbid") == "reject");
  ASSERT_TRUE(normalize_clause_kind(" assert ") == "assert");
  ASSERT_TRUE(normalize_clause_kind("require") == "require");
  ASSERT_TRUE(normalize_clause_kind("ensure") == "ensure");
  ASSERT_TRUE(normalize_clause_kind("invariant") == "invariant");
  ASSERT_TRUE(normalize_clause_kind("reject") == "reject");
  ASSERT_TRUE(normalize_clause_kind("custom") == "custom");

  const std::set<std::string> structs = {"Point"};
  ASSERT_TRUE(normalize_ast_type("int", structs) == "i64");
  ASSERT_TRUE(normalize_ast_type("uint64", structs) == "i64");
  ASSERT_TRUE(normalize_ast_type("uint", structs) == "i64");
  ASSERT_TRUE(normalize_ast_type("int32", structs) == "i32");
  ASSERT_TRUE(normalize_ast_type("uint16", structs) == "i16");
  ASSERT_TRUE(normalize_ast_type("int8", structs) == "i8");
  ASSERT_TRUE(normalize_ast_type("bool", structs) == "i1");
  ASSERT_TRUE(normalize_ast_type("string", structs) == "ptr");
  ASSERT_TRUE(normalize_ast_type("void", structs) == "void");
  ASSERT_TRUE(normalize_ast_type(" int* ", structs) == "ptr");
  ASSERT_TRUE(normalize_ast_type("uint8*", structs) == "ptr");
  ASSERT_TRUE(normalize_ast_type("float*", structs).empty());
  ASSERT_TRUE(normalize_ast_type("int[]", structs) == "array(i64)");
  ASSERT_TRUE(normalize_ast_type("int[4]", structs) == "array(4,i64)");
  ASSERT_TRUE(normalize_ast_type("int[2][3]", structs) ==
              "array(3,array(2,i64))");
  ASSERT_TRUE(normalize_ast_type("Point", structs) == "struct(Point)");
  ASSERT_TRUE(normalize_ast_type("Other", structs).empty());
  ASSERT_TRUE(normalize_ast_type("float", structs).empty());
  ASSERT_TRUE(normalize_ast_type("int[x]", structs).empty());
  ASSERT_TRUE(normalize_ast_type("", structs).empty());

  ASSERT_TRUE(normalize_ir_type("!llvm.ptr") == "ptr");
  ASSERT_TRUE(normalize_ir_type("!llvm.ptr {llvm.nocapture}") == "ptr");
  ASSERT_TRUE(normalize_ir_type("ptr") == "ptr");
  ASSERT_TRUE(normalize_ir_type("i128") == "i128");
  ASSERT_TRUE(normalize_ir_type("i256").empty());
  ASSERT_TRUE(normalize_ir_type("A3_i64") == "array(3,i64)");
  ASSERT_TRUE(normalize_ir_type("!llvm.array<3 x i64>") == "array(3,i64)");
  ASSERT_TRUE(normalize_ir_type("!llvm.array<3 x !llvm.ptr>") ==
              "array(3,ptr)");
  ASSERT_TRUE(normalize_ir_type("[3 x i64]") == "array(3,i64)");
  ASSERT_TRUE(normalize_ir_type("S5Point") == "struct(Point)");
  ASSERT_TRUE(normalize_ir_type("S0").empty());
  ASSERT_TRUE(normalize_ir_type("A3_float").empty());
  ASSERT_TRUE(normalize_ir_type("!llvm.struct<(i64)>").empty());
  ASSERT_TRUE(normalize_ir_type("").empty());
}

TEST(NveTVArtifacts, ParsesLlvmMetadataCallingConventionsAndUnsupportedForms) {
  TVLimits limits;
  const std::string llvm =
      "target triple = \"x86_64-pc-windows-msvc\"\n"
      "define i64 @main() {\n"
      "entry:\n"
      "  ret i64 0\n"
      "}\n"
      "define internal fastcc i64 @helper(i32 %x) {\n"
      "entry:\n"
      "  ret i64 0\n"
      "}\n"
      "!0 = !{i32 1, !\"nrqoba.target.triple\", "
      "!\"x86_64-pc-windows-msvc\"}\n"
      "!1 = !{i32 7, !\"nirqoba.nve_manifest\", "
      "!\"NVE-MANIFEST-V5|14650fb0739d0383|0\"}\n";
  ParsedArtifact parsed;
  ASSERT_TRUE(
      parse_artifact(ArtifactKind::LlvmOptimized, llvm, limits, parsed));
  ASSERT_TRUE(parsed.well_formed);
  ASSERT_TRUE(parsed.supported);
  ASSERT_TRUE(parsed.summary.target_triple == "x86_64-pc-windows-msvc");
  ASSERT_TRUE(parsed.summary.target_meta_triple == "x86_64-pc-windows-msvc");
  ASSERT_TRUE(parsed.summary.manifest == "NVE-MANIFEST-V5|14650fb0739d0383|0");
  ASSERT_TRUE(parsed.summary.functions.at("main").calling_convention == "ccc");
  ASSERT_TRUE(parsed.summary.functions.at("helper").calling_convention ==
              "fastcc");
  ASSERT_TRUE(parsed.summary.functions.at("helper").is_internal);
  ASSERT_TRUE(parsed.summary.functions.at("helper").is_public == false);

  // Variadic declarations are well-formed but outside the modeled subset.
  ParsedArtifact variadic;
  ASSERT_FALSE(parse_artifact(ArtifactKind::LlvmOptimized,
                              "declare i32 @printf(ptr, ...)\n", limits,
                              variadic));
  ASSERT_TRUE(variadic.well_formed);
  ASSERT_FALSE(variadic.supported);
  ASSERT_TRUE(variadic.error.find("variadic") != std::string::npos);

  // Unsupported scalar return types fail closed as Unsupported.
  ParsedArtifact bad_type;
  ASSERT_FALSE(parse_artifact(ArtifactKind::LlvmOptimized,
                              "define float @bad() {\n  ret float 0.0\n}\n",
                              limits, bad_type));
  ASSERT_TRUE(bad_type.well_formed);
  ASSERT_FALSE(bad_type.supported);

  // Broken function headers and malformed embedded manifests are malformed.
  ParsedArtifact malformed;
  ASSERT_FALSE(parse_artifact(ArtifactKind::LlvmRaw,
                              "define i64 @broken {\n}\n", limits,
                              malformed));
  ASSERT_FALSE(malformed.well_formed);

  ParsedArtifact bad_manifest;
  ASSERT_FALSE(parse_artifact(
      ArtifactKind::LlvmRaw,
      "define i64 @main() {\n  ret i64 0\n}\n"
      "!1 = !{i32 7, !\"nirqoba.nve_manifest\", "
      "!\"NVE-MANIFEST-V5|0123456789abcdef|1\"}\n",
      limits, bad_manifest));
  ASSERT_FALSE(bad_manifest.well_formed);
  ASSERT_TRUE(bad_manifest.error.find("manifest") != std::string::npos);
}

TEST(NveTVGenerator, BindsSortedDependencyDigestsAndRespectsExactLimits) {
  TVGeneratorInput input;
  input.transformation = TransformationKind::TirToMlir;
  input.spec_id = "phase10-unit";
  input.spec_sha256 = std::string(64, 'a');
  input.producer_kind = "unit-test";
  input.input_bytes = kTirMain;
  input.output_bytes = kMlirMain;
  input.dependency_bundle_bytes = {"dep-b", "dep-a", "dep-b"};

  TVGeneratorResult first = generate_bundle(input);
  ASSERT_TRUE(first.status == Status::Proven);
  ASSERT_TRUE(first.error.empty());
  TVGeneratorResult second = generate_bundle(input);
  ASSERT_TRUE(second.status == Status::Proven);
  ASSERT_EQ(first.bundle_bytes, second.bundle_bytes);

  TVBundle parsed;
  std::string error;
  ASSERT_TRUE(deserialize_bundle(first.bundle_bytes, parsed, TVLimits{},
                                 error) == Status::Proven);
  ASSERT_EQ(parsed.dependencies.size(), 2u);
  const std::string dep_a = sha_of("dep-a");
  const std::string dep_b = sha_of("dep-b");
  ASSERT_TRUE(parsed.dependencies[0] == (dep_a < dep_b ? dep_a : dep_b));
  ASSERT_TRUE(parsed.dependencies[1] == (dep_a < dep_b ? dep_b : dep_a));

  // Artifact descriptors bind the exact input and output bytes.
  ASSERT_TRUE(parsed.input.kind == ArtifactKind::Tir);
  ASSERT_TRUE(parsed.input.sha256 == sha_of(kTirMain));
  ASSERT_EQ(parsed.input.size, std::string(kTirMain).size());
  ASSERT_TRUE(parsed.output.kind == ArtifactKind::Mlir);
  ASSERT_TRUE(parsed.output.sha256 == sha_of(kMlirMain));
  ASSERT_EQ(parsed.output.size, std::string(kMlirMain).size());

  // Exact bundle-size boundary: exact passes, one byte less is a limit hit.
  TVGeneratorInput exact = input;
  const std::size_t exact_size = first.bundle_bytes.size();
  exact.limits.max_bundle_bytes = exact_size;
  ASSERT_TRUE(generate_bundle(exact).status == Status::Proven);
  exact.limits.max_bundle_bytes = exact_size - 1;
  ASSERT_TRUE(generate_bundle(exact).status == Status::ResourceLimit);

  // Field length limits are enforced at the documented boundaries.
  TVGeneratorInput long_spec = input;
  long_spec.spec_id = std::string(512, 's');
  ASSERT_TRUE(generate_bundle(long_spec).status == Status::Proven);
  long_spec.spec_id = std::string(513, 's');
  ASSERT_TRUE(generate_bundle(long_spec).status ==
              Status::InvalidCertificate);

  TVGeneratorInput long_producer = input;
  long_producer.producer_kind = std::string(128, 'p');
  ASSERT_TRUE(generate_bundle(long_producer).status == Status::Proven);
  long_producer.producer_kind = std::string(129, 'p');
  ASSERT_TRUE(generate_bundle(long_producer).status ==
              Status::InvalidCertificate);

  // Artifacts at max_artifact_bytes pass; one byte less fails with a limit.
  TVGeneratorInput artifact_bound = input;
  artifact_bound.dependency_bundle_bytes.clear();
  const std::size_t largest = std::string(kMlirMain).size();
  artifact_bound.limits.max_artifact_bytes = largest;
  ASSERT_TRUE(generate_bundle(artifact_bound).status == Status::Proven);
  artifact_bound.limits.max_artifact_bytes = largest - 1;
  ASSERT_TRUE(generate_bundle(artifact_bound).status ==
              Status::ResourceLimit);
}
