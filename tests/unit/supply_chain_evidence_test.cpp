// S6 provenance, attestation and artifact manifest unit tests (1.262-beta).
#include "test_harness.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>

#include "nirqoba/NVE/ProofCrypto.h"
#include "nirqoba/SupplyChain/ArtifactManifest.h"
#include "nirqoba/SupplyChain/Attestation.h"
#include "nirqoba/SupplyChain/BuildProvenance.h"
#include "nirqoba/SupplyChain/AuditEmitter.h"
#include "nirqoba/SupplyChain/Digest.h"
#include "nirqoba/SupplyChain/EvidenceIO.h"

using namespace nirq::supplychain;

namespace {

std::filesystem::path unique_ev_dir(const char* tag) {
  static std::atomic<int> counter{0};
  const auto dir = std::filesystem::temp_directory_path() /
                   (std::string("nrq_s6_ev_") + tag + "_" +
                    std::to_string(counter.fetch_add(1)) + "_" +
                    std::to_string(std::rand()));
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  std::filesystem::create_directories(dir, ec);
  return dir;
}

BuildProvenance sample_provenance() {
  BuildProvenance p;
  p.compiler_version = "1.262-beta";
  p.compiler_digest_state = "present";
  p.compiler_sha256 = nirq::nve::proof::sha256_hex("nirqoba-compiler");
  p.source_revision_state = "commit";
  p.source_revision = std::string(40, 'a');
  p.build_target = "x86_64-pc-windows-msvc";
  p.build_optimization = "O2";
  p.build_ipo = "standard";
  p.build_pgo = "none";
  p.build_runtime = "production";
  p.capabilities = {"net.tcp", "fs.read"};
  p.cfg_symbols = {"feature_x", "debug_metrics"};
  p.link_libs = {"ws2_32", "bcrypt"};
  p.link_args = {"/DEBUG:NONE"};
  FileDigest source;
  ASSERT_TRUE(digest_bytes("fn main() {}", source));
  p.inputs.push_back({"source", "src/main.nrqba", source});
  FileDigest manifest;
  ASSERT_TRUE(digest_bytes("Nirqoba.toml", manifest));
  p.inputs.push_back({"manifest", "Nirqoba.toml", manifest});
  FileDigest tool;
  ASSERT_TRUE(digest_bytes("lld-link", tool));
  p.tools.push_back({"linker", "toolchain/lld-link.exe", "present", tool});
  p.tools.push_back({"runtime", "nirqoba_runtime.lib", "unavailable", {}});
  p.environment.push_back(
      {"VULKAN_SDK", nirq::nve::proof::sha256_hex("C:/VulkanSDK")});
  p.dependencies.push_back({"utils", "0.1.0", std::string(64, 'b')});
  FileDigest artifact;
  ASSERT_TRUE(digest_bytes("MZ artifact bytes", artifact));
  p.artifact_sha256 = artifact.sha256;
  p.artifact_size = artifact.size_bytes;
  return p;
}

}  // namespace

TEST(SupplyChainProvenance, CanonicalRoundTripDeterministicAndTamperRejected) {
  BuildProvenance p = sample_provenance();
  std::string text;
  std::string error;
  ASSERT_TRUE(p.to_text(text, error));
  // Second serialization is byte-identical even with reversed input lists.
  BuildProvenance reversed = p;
  std::reverse(reversed.inputs.begin(), reversed.inputs.end());
  std::reverse(reversed.capabilities.begin(), reversed.capabilities.end());
  std::string text2;
  ASSERT_TRUE(reversed.to_text(text2, error));
  ASSERT_EQ(text, text2);

  BuildProvenance parsed;
  ASSERT_TRUE(BuildProvenance::parse(text, parsed, error));
  std::string retext;
  ASSERT_TRUE(parsed.to_text(retext, error));
  ASSERT_EQ(retext, text);
  ASSERT_EQ(parsed.dependencies.size(), std::size_t{1});
  ASSERT_EQ(parsed.tools.size(), std::size_t{2});

  FileDigest digest;
  ASSERT_TRUE(p.content_digest(digest, error));
  ASSERT_TRUE(digest.sha256 == nirq::nve::proof::sha256_hex(text));

  std::string tampered = text;
  const std::size_t pos = tampered.find("build_target=x86_64");
  ASSERT_TRUE(pos != std::string::npos);
  tampered[pos + 13] = 'y';
  BuildProvenance bad;
  ASSERT_FALSE(BuildProvenance::parse(tampered, bad, error));
}

TEST(SupplyChainProvenance, FailsClosedOnUnsupportedClaimsAndMissingBinding) {
  BuildProvenance p = sample_provenance();
  std::string text;
  std::string error;
  p.reproducibility = "reproducible";
  ASSERT_FALSE(p.to_text(text, error));
  p = sample_provenance();
  p.artifact_sha256.clear();
  ASSERT_FALSE(p.to_text(text, error));
  p = sample_provenance();
  p.compiler_digest_state = "present";
  p.compiler_sha256.clear();
  ASSERT_FALSE(p.to_text(text, error));
  p = sample_provenance();
  p.source_worktree_state = "clean";
  ASSERT_FALSE(p.to_text(text, error));
  // Non-allowlisted environment variable names are rejected.
  p = sample_provenance();
  p.environment.push_back({"SECRET_TOKEN", nirq::nve::proof::sha256_hex("x")});
  ASSERT_FALSE(p.to_text(text, error));
}

TEST(SupplyChainProvenance, GitMetadataCaptureAndPathLabels) {
  const auto dir = unique_ev_dir("git");
  std::string revision;
  std::string state;
  capture_git_revision(dir, revision, state);
  ASSERT_EQ(state, std::string("unavailable"));
  ASSERT_TRUE(revision.empty());

  const auto git = dir / ".git";
  std::filesystem::create_directories(git / "refs" / "heads");
  {
    std::ofstream head(git / "HEAD", std::ios::binary);
    head << "ref: refs/heads/main\n";
    std::ofstream ref(git / "refs" / "heads" / "main", std::ios::binary);
    ref << std::string(40, 'c') << "\n";
  }
  capture_git_revision(dir, revision, state);
  ASSERT_EQ(state, std::string("commit"));
  ASSERT_EQ(revision, std::string(40, 'c'));

  std::error_code ec;
  std::filesystem::remove(git / "refs" / "heads" / "main", ec);
  {
    std::ofstream packed(git / "packed-refs", std::ios::binary);
    packed << "# pack-refs with: peeled\n" << std::string(40, 'd')
           << " refs/heads/main\n";
  }
  capture_git_revision(dir, revision, state);
  ASSERT_EQ(state, std::string("commit"));
  ASSERT_EQ(revision, std::string(40, 'd'));

  {
    std::ofstream head(git / "HEAD", std::ios::binary);
    head << "not a revision\n";
  }
  capture_git_revision(dir, revision, state);
  ASSERT_EQ(state, std::string("unavailable"));

  std::filesystem::create_directories(dir / "src");
  {
    std::ofstream src(dir / "src" / "main.nrqba", std::ios::binary);
    src << "fn main() {}";
  }
  ASSERT_EQ(path_label(dir / "src" / "main.nrqba", dir),
            std::string("src/main.nrqba"));
  ASSERT_EQ(path_label(dir / "src" / "main.nrqba", dir / "src"),
            std::string("main.nrqba"));
  std::filesystem::remove_all(dir, ec);
}

TEST(SupplyChainAttestation, BindsArtifactAndProvenanceDigests) {
  BuildProvenance p = sample_provenance();
  std::string provenance_text;
  std::string error;
  ASSERT_TRUE(p.to_text(provenance_text, error));
  FileDigest artifact;
  ASSERT_TRUE(digest_bytes("MZ artifact bytes", artifact));
  Attestation attestation;
  ASSERT_TRUE(create_attestation(p, provenance_text, "app.exe", artifact,
                                 attestation, error));
  std::string text;
  ASSERT_TRUE(attestation.to_text(text, error));
  Attestation parsed;
  ASSERT_TRUE(Attestation::parse(text, parsed, error));
  ASSERT_TRUE(verify_attestation(parsed, provenance_text, artifact, error));

  FileDigest other;
  ASSERT_TRUE(digest_bytes("MZ different bytes", other));
  ASSERT_FALSE(verify_attestation(parsed, provenance_text, other, error));
  ASSERT_FALSE(create_attestation(p, provenance_text, "app.exe", other,
                                  attestation, error));
  // Tampering with the provenance invalidates its digest binding.
  std::string tampered = provenance_text;
  tampered[tampered.find("compiler_version=")] = 'X';
  ASSERT_FALSE(verify_attestation(parsed, tampered, artifact, error));
  // Tampering with the attestation document is rejected by the footer.
  std::string bad = text;
  bad[bad.find("artifact_name")] = 'A';
  Attestation parse_bad;
  ASSERT_FALSE(Attestation::parse(bad, parse_bad, error));
}

TEST(SupplyChainArtifactManifest, VerifiesPayloadAndRejectsEscapes) {
  const auto root = unique_ev_dir("payload");
  std::filesystem::create_directories(root / "bin");
  std::string error;
  ASSERT_TRUE(write_file_atomic(root / "bin" / "app.exe", "binary", error));
  ASSERT_TRUE(write_file_atomic(root / "readme.txt", "docs", error));
  ArtifactManifest manifest;
  FileDigest binary;
  FileDigest docs;
  ASSERT_TRUE(digest_file(root / "bin" / "app.exe", binary, error));
  ASSERT_TRUE(digest_file(root / "readme.txt", docs, error));
  manifest.entries.push_back({"binary", "bin/app.exe", binary});
  manifest.entries.push_back({"doc", "readme.txt", docs});
  std::string text;
  ASSERT_TRUE(manifest.to_text(text, error));
  ArtifactManifest parsed;
  ASSERT_TRUE(ArtifactManifest::parse(text, parsed, error));
  ASSERT_TRUE(verify_artifact_manifest(parsed, root, error));

  ASSERT_TRUE(write_file_atomic(root / "readme.txt", "changed", error));
  ASSERT_FALSE(verify_artifact_manifest(parsed, root, error));
  ASSERT_TRUE(write_file_atomic(root / "readme.txt", "docs", error));
  ASSERT_TRUE(verify_artifact_manifest(parsed, root, error));

  ArtifactManifest unsafe;
  unsafe.entries.push_back({"binary", "../escape.exe", binary});
  ASSERT_FALSE(unsafe.to_text(text, error));
  ASSERT_FALSE(is_safe_relative_path("/absolute"));
  ASSERT_FALSE(is_safe_relative_path("C:/drive"));
  ASSERT_FALSE(is_safe_relative_path("a/../b"));
  ASSERT_FALSE(is_safe_relative_path("CON"));
  ASSERT_FALSE(is_safe_relative_path("dir/nul.txt"));
  ASSERT_FALSE(is_safe_relative_path("a/COM1"));
  ASSERT_FALSE(is_safe_relative_path("a/b."));
  ASSERT_FALSE(is_safe_relative_path("a/b "));
  ASSERT_TRUE(is_safe_relative_path("a/console.txt"));
  ASSERT_TRUE(is_safe_relative_path("a/b.bin"));
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
}

TEST(SupplyChainEvidenceIO, LoadsValidDocumentsAndRejectsUnsafeInput) {
  const auto dir = unique_ev_dir("io");
  std::string error;

  // Policy document: canonical round-trip, missing path, directory, oversized
  // document, tampered body and non-canonical line endings.
  SupplyChainPolicy policy;
  policy.require_provenance = true;
  policy.require_attestation = true;
  policy.require_signature = true;
  policy.require_lockfile = true;
  policy.require_audit = true;
  policy.rollback_mode = "enforce";
  policy.allowed_algorithms = {"hmac-sha256-v1"};
  std::string policy_text;
  ASSERT_TRUE(policy.to_text(policy_text, error));
  ASSERT_TRUE(write_file_atomic(dir / "policy.txt", policy_text, error));
  SupplyChainPolicy loaded_policy;
  ASSERT_TRUE(load_policy_document(dir / "policy.txt", loaded_policy, error));
  ASSERT_TRUE(loaded_policy.require_audit);
  ASSERT_TRUE(loaded_policy.require_signature);
  ASSERT_EQ(loaded_policy.rollback_mode, std::string("enforce"));

  ASSERT_FALSE(load_policy_document(dir / "missing.txt", loaded_policy, error));
  ASSERT_TRUE(error.find("not a plain regular file") != std::string::npos);
  ASSERT_FALSE(load_policy_document(dir, loaded_policy, error));
  ASSERT_TRUE(error.find("not a plain regular file") != std::string::npos);

  const std::string oversized(kMaxRollbackDocumentBytes + 1, 'a');
  ASSERT_TRUE(write_file_atomic(dir / "oversized.txt", oversized, error));
  RollbackState oversized_state;
  ASSERT_FALSE(
      load_rollback_document(dir / "oversized.txt", oversized_state, error));
  ASSERT_TRUE(error.find("length limit") != std::string::npos);

  std::string tampered_policy = policy_text;
  const std::size_t flag_pos = tampered_policy.find("require_signature=true");
  ASSERT_TRUE(flag_pos != std::string::npos);
  tampered_policy[flag_pos + 18] = 'X';
  ASSERT_TRUE(write_file_atomic(dir / "tampered_policy.txt", tampered_policy,
                                error));
  ASSERT_FALSE(
      load_policy_document(dir / "tampered_policy.txt", loaded_policy, error));
  ASSERT_TRUE(error.find("invalid policy") != std::string::npos);
  ASSERT_TRUE(error.find("require_signature=Xrue") == std::string::npos);

  std::string crlf_policy;
  for (const char ch : policy_text) {
    if (ch == '\n') crlf_policy.push_back('\r');
    crlf_policy.push_back(ch);
  }
  ASSERT_TRUE(write_file_atomic(dir / "crlf_policy.txt", crlf_policy, error));
  ASSERT_FALSE(
      load_policy_document(dir / "crlf_policy.txt", loaded_policy, error));

  // HMAC key files: 16..64 bytes accepted; outside that range rejected without
  // echoing key bytes.
  std::vector<std::uint8_t> key = {
      '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'a', 'b',
      'c', 'd', 'e', 'f', '0', '1', '2', '3', '4', '5', '6', '7',
      '8', '9', 'a', 'b', 'c', 'd', 'e', 'f'};
  ASSERT_TRUE(write_file_atomic(dir / "key.bin",
                                std::string(key.begin(), key.end()), error));
  std::vector<std::uint8_t> loaded_key;
  ASSERT_TRUE(load_hmac_key_document(dir / "key.bin", loaded_key, error));
  ASSERT_TRUE(loaded_key == key);

  for (const std::size_t size : {std::size_t{16}, std::size_t{64}}) {
    const std::string valid_key = std::string(size, 'v');
    ASSERT_TRUE(write_file_atomic(dir / "sized.key", valid_key, error));
    ASSERT_TRUE(load_hmac_key_document(dir / "sized.key", loaded_key, error));
    ASSERT_EQ(loaded_key.size(), size);
  }
  const std::string short_key = "shortkey-15byte";
  ASSERT_EQ(short_key.size(), std::size_t{15});
  ASSERT_TRUE(write_file_atomic(dir / "short.key", short_key, error));
  ASSERT_FALSE(load_hmac_key_document(dir / "short.key", loaded_key, error));
  ASSERT_TRUE(error.find("16..64 bytes") != std::string::npos);
  ASSERT_TRUE(error.find(short_key) == std::string::npos);

  const std::string long_key(65, 'k');
  ASSERT_TRUE(write_file_atomic(dir / "long.key", long_key, error));
  ASSERT_FALSE(load_hmac_key_document(dir / "long.key", loaded_key, error));
  ASSERT_TRUE(error.find("length limit") != std::string::npos);
  ASSERT_TRUE(error.find(long_key) == std::string::npos);
  ASSERT_FALSE(load_hmac_key_document(dir / "missing.key", loaded_key, error));

  // Trust store: HMAC key identifier only, no secret material.
  TrustStore store;
  store.keys.push_back({hmac_key_id(key), std::string(kHmacSha256V1), "active",
                        {}});
  std::string store_text;
  ASSERT_TRUE(store.to_text(store_text, error));
  ASSERT_TRUE(write_file_atomic(dir / "trust.txt", store_text, error));
  TrustStore loaded_store;
  ASSERT_TRUE(load_trust_store_document(dir / "trust.txt", loaded_store, error));
  ASSERT_EQ(loaded_store.keys.size(), std::size_t{1});
  ASSERT_TRUE(loaded_store.find(hmac_key_id(key)) != nullptr);
  ASSERT_TRUE(loaded_store.find("hmac-0000000000000000") == nullptr);

  TrustStore secret_store = store;
  secret_store.keys[0].material = {1, 2, 3};
  std::string secret_store_text;
  ASSERT_FALSE(secret_store.to_text(secret_store_text, error));
  ASSERT_TRUE(error.find("must not contain HMAC secret material") !=
              std::string::npos);

  // Signature envelope over a payload.
  SignatureEnvelope envelope;
  ASSERT_TRUE(sign_hmac_sha256(key, "payload bytes", envelope, error));
  std::string envelope_text;
  ASSERT_TRUE(envelope.to_text(envelope_text, error));
  ASSERT_TRUE(
      write_file_atomic(dir / "signature.txt", envelope_text, error));
  SignatureEnvelope loaded_envelope;
  ASSERT_TRUE(load_signature_document(dir / "signature.txt", loaded_envelope,
                                      error));
  ASSERT_EQ(loaded_envelope.key_id, envelope.key_id);
  ASSERT_EQ(loaded_envelope.signature_hex, envelope.signature_hex);
  std::string bad_envelope = envelope_text;
  const std::size_t envelope_pos = bad_envelope.find("payload_sha256=");
  ASSERT_TRUE(envelope_pos != std::string::npos);
  bad_envelope[envelope_pos + 16] =
      bad_envelope[envelope_pos + 16] == '0' ? '1' : '0';
  ASSERT_TRUE(
      write_file_atomic(dir / "bad_signature.txt", bad_envelope, error));
  ASSERT_FALSE(load_signature_document(dir / "bad_signature.txt",
                                       loaded_envelope, error));
  ASSERT_TRUE(error.find("invalid signature") != std::string::npos);

  // Provenance and attestation documents.
  BuildProvenance provenance = sample_provenance();
  std::string provenance_text;
  ASSERT_TRUE(provenance.to_text(provenance_text, error));
  ASSERT_TRUE(write_file_atomic(dir / "provenance.txt", provenance_text,
                                error));
  BuildProvenance loaded_provenance;
  std::string loaded_raw;
  ASSERT_TRUE(load_provenance_document(dir / "provenance.txt",
                                       loaded_provenance, loaded_raw, error));
  ASSERT_EQ(loaded_raw, provenance_text);
  ASSERT_EQ(loaded_provenance.artifact_sha256, provenance.artifact_sha256);
  std::string bad_provenance = provenance_text;
  bad_provenance[bad_provenance.find("build_target=") + 13] = 'y';
  ASSERT_TRUE(write_file_atomic(dir / "bad_provenance.txt", bad_provenance,
                                error));
  ASSERT_FALSE(load_provenance_document(dir / "bad_provenance.txt",
                                        loaded_provenance, loaded_raw, error));
  ASSERT_TRUE(error.find("invalid provenance") != std::string::npos);

  FileDigest artifact;
  ASSERT_TRUE(digest_bytes("MZ artifact bytes", artifact));
  Attestation attestation;
  ASSERT_TRUE(create_attestation(provenance, provenance_text, "app.exe",
                                 artifact, attestation, error));
  std::string attestation_text;
  ASSERT_TRUE(attestation.to_text(attestation_text, error));
  ASSERT_TRUE(write_file_atomic(dir / "attestation.txt", attestation_text,
                                error));
  Attestation loaded_attestation;
  std::string loaded_attestation_raw;
  ASSERT_TRUE(load_attestation_document(dir / "attestation.txt",
                                        loaded_attestation,
                                        loaded_attestation_raw, error));
  ASSERT_EQ(loaded_attestation_raw, attestation_text);
  ASSERT_TRUE(loaded_attestation_raw == attestation_text);
  std::string bad_attestation = attestation_text;
  const std::size_t att_pos = bad_attestation.find("artifact_name=");
  ASSERT_TRUE(att_pos != std::string::npos);
  bad_attestation[att_pos + 16] =
      bad_attestation[att_pos + 16] == 'a' ? 'b' : 'a';
  ASSERT_TRUE(write_file_atomic(dir / "bad_attestation.txt", bad_attestation,
                                error));
  ASSERT_FALSE(load_attestation_document(dir / "bad_attestation.txt",
                                         loaded_attestation,
                                         loaded_attestation_raw, error));

  // Lockfile document.
  Lockfile lock;
  lock.root_name = "app";
  lock.root_version = "1.0.0";
  lock.root_tree_sha256 = nirq::nve::proof::sha256_hex("root-tree");
  lock.dependencies.push_back(
      {"dep", "0.2.0", nirq::nve::proof::sha256_hex("dep-tree")});
  std::string lock_text;
  ASSERT_TRUE(lock.to_text(lock_text, error));
  ASSERT_TRUE(write_file_atomic(dir / "Nirqoba.lock", lock_text, error));
  Lockfile loaded_lock;
  ASSERT_TRUE(load_lockfile_document(dir / "Nirqoba.lock", loaded_lock, error));
  ASSERT_EQ(loaded_lock.dependencies.size(), std::size_t{1});
  ASSERT_EQ(loaded_lock.dependencies[0].version, std::string("0.2.0"));
  std::string bad_lock = lock_text;
  const std::size_t lock_pos = bad_lock.find("root_version=");
  ASSERT_TRUE(lock_pos != std::string::npos);
  bad_lock[lock_pos + 15] = '2';
  ASSERT_TRUE(write_file_atomic(dir / "bad.lock", bad_lock, error));
  ASSERT_FALSE(load_lockfile_document(dir / "bad.lock", loaded_lock, error));

  // Authenticated rollback state.
  RollbackState rollback;
  rollback.product = "nirqoba";
  rollback.version = "1.262-beta";
  rollback.epoch = 1;
  rollback.artifact_sha256 = artifact.sha256;
  ASSERT_TRUE(sign_rollback_state(key, rollback, error));
  std::string rollback_text;
  ASSERT_TRUE(rollback.to_text(rollback_text, error));
  ASSERT_TRUE(write_file_atomic(dir / "rollback.txt", rollback_text, error));
  RollbackState loaded_rollback;
  ASSERT_TRUE(load_rollback_document(dir / "rollback.txt", loaded_rollback,
                                     error));
  ASSERT_TRUE(verify_rollback_state(key, loaded_rollback, error));
  std::string bad_rollback = rollback_text;
  const std::size_t rb_pos = bad_rollback.find("epoch=1");
  ASSERT_TRUE(rb_pos != std::string::npos);
  bad_rollback[rb_pos + 6] = '2';
  ASSERT_TRUE(write_file_atomic(dir / "bad_rollback.txt", bad_rollback, error));
  ASSERT_FALSE(
      load_rollback_document(dir / "bad_rollback.txt", loaded_rollback, error));

  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

TEST(SupplyChainProvenance, S13ProvenanceMutationAndTruncationFuzz) {
  BuildProvenance p = sample_provenance();
  std::string text;
  std::string error;
  ASSERT_TRUE(p.to_text(text, error));
  BuildProvenance parsed;
  ASSERT_TRUE(BuildProvenance::parse(text, parsed, error));

  for (std::size_t len = 0; len < text.size(); ++len) {
    BuildProvenance out;
    std::string e;
    EXPECT_FALSE(BuildProvenance::parse(text.substr(0, len), out, e));
  }
  // NUL/CR injection anywhere fails closed; accepted mutations must remain
  // canonical on re-serialization.
  for (std::size_t pos = 0; pos < text.size(); pos += 13) {
    BuildProvenance out;
    std::string e;
    std::string with_cr = text;
    with_cr.insert(pos, 1, '\r');
    EXPECT_FALSE(BuildProvenance::parse(with_cr, out, e));
    std::string with_nul = text;
    with_nul.insert(pos, 1, '\0');
    EXPECT_FALSE(BuildProvenance::parse(with_nul, out, e));
    std::string mutated = text;
    mutated[pos] = mutated[pos] == 'X' ? 'Y' : 'X';
    if (BuildProvenance::parse(mutated, out, e)) {
      std::string reserialized;
      std::string re_error;
      ASSERT_TRUE(out.to_text(reserialized, re_error));
      EXPECT_EQ(reserialized, mutated);
    }
  }
}

TEST(SupplyChainArtifactManifest, S13PathMatrixAndManifestMutationFuzz) {
  const char* rejected[] = {
      "", ".", "..", "../a", "a/../b", "/abs", "a\\b", "C:foo",
      "C:/foo", "a//b", "a/./b", "a/b/", "a/b.", "a/b ", "CON", "con.txt",
      "aux", "NUL.txt", "COM1", "LPT9.log", "a/\nb", "a/\rb"};
  for (const char* path : rejected) {
    EXPECT_FALSE(is_safe_relative_path(path));
  }
  for (const char* path : {"a\\b", "a/../b", "a/\0/"}) {
    EXPECT_FALSE(is_safe_relative_path(path));
  }
  const std::string embedded_nul = std::string("a/") + '\0' + "b";
  EXPECT_FALSE(is_safe_relative_path(embedded_nul));
  const char* accepted[] = {"a", "a.txt", "dir/file.bin",
                            "dir/sub-dir/x_1.obj", "a/b/c"};
  for (const char* path : accepted) {
    EXPECT_TRUE(is_safe_relative_path(path));
  }

  ArtifactManifest manifest;
  manifest.format_version = "1";
  manifest.entries.push_back(
      {"primary", "bin/app.exe", {std::string(64, 'a'), 42}});
  manifest.entries.push_back(
      {"runtime-library", "lib/runtime.dll", {std::string(64, 'b'), 7}});
  std::string text;
  std::string error;
  ASSERT_TRUE(manifest.to_text(text, error));
  ArtifactManifest parsed;
  ASSERT_TRUE(ArtifactManifest::parse(text, parsed, error));
  ASSERT_EQ(parsed.entries.size(), std::size_t{2});
  EXPECT_EQ(parsed.entries[0].digest.sha256, manifest.entries[0].digest.sha256);

  for (std::size_t len = 0; len < text.size(); ++len) {
    ArtifactManifest out;
    std::string e;
    EXPECT_FALSE(ArtifactManifest::parse(text.substr(0, len), out, e));
  }
  for (std::size_t pos = 0; pos < text.size(); pos += 9) {
    ArtifactManifest out;
    std::string e;
    std::string nul = text;
    nul.insert(pos, 1, '\0');
    EXPECT_FALSE(ArtifactManifest::parse(nul, out, e));
    std::string mutated = text;
    mutated[pos] = mutated[pos] == 'X' ? 'Y' : 'X';
    if (ArtifactManifest::parse(mutated, out, e)) {
      std::string reserialized;
      std::string re;
      ASSERT_TRUE(out.to_text(reserialized, re));
      EXPECT_EQ(reserialized, mutated);
    }
  }
  ArtifactManifest bad;
  bad.entries.push_back({"primary", "../escape", {std::string(64, 'a'), 1}});
  std::string ignored;
  EXPECT_FALSE(bad.to_text(ignored, error));
}

TEST(SupplyChainAuditEmitter, EnforcesDeliveryRulesAndRejectsInvalidEvents) {
  std::string error;
  AuditOutcome recorded;
  recorded.delivery = AuditDelivery::Recorded;
  recorded.code = 0;
  ASSERT_TRUE(audit_policy_satisfied(recorded, false,
                                     "compiler.artifact_verified", error));
  ASSERT_TRUE(audit_policy_satisfied(recorded, true,
                                     "compiler.artifact_verified", error));

  AuditOutcome unconfigured;
  unconfigured.delivery = AuditDelivery::Unconfigured;
  ASSERT_TRUE(audit_policy_satisfied(unconfigured, false,
                                     "compiler.artifact_verified", error));
  ASSERT_FALSE(audit_policy_satisfied(unconfigured, true,
                                      "compiler.artifact_verified", error));
  ASSERT_TRUE(error.find("requires audit delivery") != std::string::npos);
  ASSERT_TRUE(error.find("compiler.artifact_verified") != std::string::npos);

  AuditOutcome failed;
  failed.delivery = AuditDelivery::Failed;
  failed.code = -4;
  ASSERT_FALSE(audit_policy_satisfied(failed, false,
                                      "compiler.signature_verified", error));
  ASSERT_TRUE(error.find("audit delivery failed") != std::string::npos);
  ASSERT_TRUE(error.find("-4") != std::string::npos);
  ASSERT_FALSE(audit_policy_satisfied(failed, true,
                                      "compiler.signature_verified", error));

  // Shape errors are rejected before any audit sink is consulted, so the
  // emitter reports a failed delivery deterministically.
  AuditOutcome invalid = emit_compiler_event(
      "app.forbidden", "success", "reason", "verify", "artifact", "corr", 0);
  ASSERT_TRUE(invalid.delivery == AuditDelivery::Failed);
  ASSERT_TRUE(invalid.code < 0);
  invalid = emit_compiler_event("compiler.artifact_verified", "bogus",
                                "reason", "verify", "artifact", "corr", 0);
  ASSERT_TRUE(invalid.delivery == AuditDelivery::Failed);
  invalid = emit_compiler_event(nullptr, "success", "reason", "verify",
                                "artifact", "corr", 0);
  ASSERT_TRUE(invalid.delivery == AuditDelivery::Failed);
}
