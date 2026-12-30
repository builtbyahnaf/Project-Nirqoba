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
#include "nirqoba/SupplyChain/Digest.h"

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
  ASSERT_TRUE(is_safe_relative_path("a/b.bin"));
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
}
