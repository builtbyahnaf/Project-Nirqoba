// S6 lockfile and project tree digest unit tests (1.262-beta).
#include "test_harness.h"

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "nirqoba/SupplyChain/Canonical.h"
#include "nirqoba/SupplyChain/Digest.h"
#include "nirqoba/SupplyChain/Lockfile.h"

using namespace nirq::supplychain;

namespace {

std::filesystem::path unique_lock_dir() {
  static std::atomic<int> counter{0};
  const auto dir = std::filesystem::temp_directory_path() /
                   ("nrq_s6_lock_" + std::to_string(counter.fetch_add(1)) + "_" +
                    std::to_string(std::rand()));
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  std::filesystem::create_directories(dir / "src", ec);
  std::filesystem::create_directories(dir / "lib", ec);
  return dir;
}

void write_text(const std::filesystem::path& path, const std::string& text) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out << text;
}

}  // namespace

TEST(SupplyChainLockfile, TreeDigestChangesWithManifestSourceOrLibrary) {
  const auto dir = unique_lock_dir();
  std::string error;
  std::string digest;
  // Missing manifest fails closed.
  ASSERT_FALSE(compute_tree_digest(dir, digest, error));
  write_text(dir / "Nirqoba.toml", "[package]\nname = \"app\"\n");
  write_text(dir / "src" / "main.nrqba", "fn main() {}\n");
  write_text(dir / "lib" / "mod.nrqba", "module app;\n");
  ASSERT_TRUE(compute_tree_digest(dir, digest, error));
  ASSERT_TRUE(is_sha256_hex(digest));
  std::string digest_again;
  ASSERT_TRUE(compute_tree_digest(dir, digest_again, error));
  ASSERT_EQ(digest, digest_again);

  write_text(dir / "src" / "main.nrqba", "fn main() { 1 }\n");
  std::string changed;
  ASSERT_TRUE(compute_tree_digest(dir, changed, error));
  ASSERT_NE(digest, changed);
  write_text(dir / "src" / "main.nrqba", "fn main() {}\n");
  ASSERT_TRUE(compute_tree_digest(dir, changed, error));
  ASSERT_EQ(digest, changed);

  write_text(dir / "Nirqoba.toml", "[package]\nname = \"app2\"\n");
  ASSERT_TRUE(compute_tree_digest(dir, changed, error));
  ASSERT_NE(digest, changed);
  write_text(dir / "Nirqoba.toml", "[package]\nname = \"app\"\n");
  write_text(dir / "lib" / "mod.nrqba", "module app2;\n");
  ASSERT_TRUE(compute_tree_digest(dir, changed, error));
  ASSERT_NE(digest, changed);

  // A new file anywhere under src/ changes the tree digest.
  write_text(dir / "lib" / "mod.nrqba", "module app;\n");
  ASSERT_TRUE(compute_tree_digest(dir, digest, error));
  write_text(dir / "src" / "extra.nrqba", "module extra;\n");
  ASSERT_TRUE(compute_tree_digest(dir, changed, error));
  ASSERT_NE(digest, changed);
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

TEST(SupplyChainLockfile, RejectsReparsePointSourceDirectory) {
  const auto dir = unique_lock_dir();
  write_text(dir / "Nirqoba.toml", "[package]\nname = \"app\"\n");
  const auto outside = std::filesystem::temp_directory_path() /
                       ("nrq_s6_lock_outside_" + std::to_string(std::rand()));
  std::error_code ec;
  std::filesystem::remove_all(outside, ec);
  std::filesystem::create_directories(outside, ec);
  write_text(outside / "external.nrqba", "fn hidden() {}\n");
#ifdef _WIN32
  std::filesystem::remove_all(dir / "src", ec);
  const std::string command =
      "cmd /d /s /c \"mklink /J \"" + (dir / "src").string() +
      "\" \"" + outside.string() + "\" >nul 2>&1\"";
  if (std::system(command.c_str()) == 0) {
    std::string digest;
    std::string error;
    ASSERT_FALSE(compute_tree_digest(dir, digest, error));
    std::filesystem::remove_all(dir / "src", ec);
  }
#else
  std::filesystem::remove_all(dir / "src", ec);
  std::filesystem::create_directory_symlink(outside, dir / "src", ec);
  if (!ec) {
    std::string digest;
    std::string error;
    ASSERT_FALSE(compute_tree_digest(dir, digest, error));
    std::filesystem::remove_all(dir / "src", ec);
  }
#endif
  std::filesystem::remove_all(outside, ec);
  std::filesystem::remove_all(dir, ec);
}

TEST(SupplyChainLockfile, S13LockfileMutationAndStructureFuzz) {
  Lockfile lock;
  lock.root_name = "app";
  lock.root_version = "0.1.0";
  lock.root_tree_sha256 = std::string(64, 'a');
  lock.dependencies.push_back({"utils", "0.2.0", std::string(64, 'b')});
  lock.dependencies.push_back({"codec", "1.0.0", std::string(64, 'c')});
  std::string text;
  std::string error;
  ASSERT_TRUE(lock.to_text(text, error));
  Lockfile parsed;
  ASSERT_TRUE(Lockfile::parse(text, parsed, error));

  for (std::size_t len = 0; len < text.size(); ++len) {
    Lockfile out;
    std::string e;
    EXPECT_FALSE(Lockfile::parse(text.substr(0, len), out, e));
  }
  for (std::size_t pos = 0; pos < text.size(); pos += 7) {
    Lockfile out;
    std::string e;
    std::string with_cr = text;
    with_cr.insert(pos, 1, '\r');
    EXPECT_FALSE(Lockfile::parse(with_cr, out, e));
    std::string with_nul = text;
    with_nul.insert(pos, 1, '\0');
    EXPECT_FALSE(Lockfile::parse(with_nul, out, e));
    std::string mutated = text;
    mutated[pos] = mutated[pos] == 'X' ? 'Y' : 'X';
    if (Lockfile::parse(mutated, out, e)) {
      std::string reserialized;
      std::string re;
      ASSERT_TRUE(out.to_text(reserialized, re));
      EXPECT_EQ(reserialized, mutated);
    }
  }

  // Duplicate dependency names and malformed digests fail closed.
  Lockfile duplicate = lock;
  duplicate.dependencies.push_back({"utils", "9.9.9", std::string(64, 'd')});
  EXPECT_FALSE(duplicate.to_text(text, error));
  Lockfile short_digest = lock;
  short_digest.root_tree_sha256 = std::string(63, 'a');
  EXPECT_FALSE(short_digest.to_text(text, error));
}

TEST(SupplyChainLockfile, CanonicalRoundTripAndMismatchDetection) {
  Lockfile lock;
  lock.root_name = "app";
  lock.root_version = "0.1.0";
  lock.root_tree_sha256 = std::string(64, 'a');
  lock.dependencies.push_back({"utils", "0.2.0", std::string(64, 'b')});
  lock.dependencies.push_back({"codec", "1.0.0", std::string(64, 'c')});
  std::string text;
  std::string error;
  ASSERT_TRUE(lock.to_text(text, error));
  // Entries are serialized sorted by name for determinism.
  ASSERT_TRUE(text.find("dependency=codec|") <
              text.find("dependency=utils|"));

  Lockfile parsed;
  ASSERT_TRUE(Lockfile::parse(text, parsed, error));
  ASSERT_EQ(parsed.dependencies.size(), std::size_t{2});
  ASSERT_TRUE(lockfiles_match(lock, parsed, error));

  Lockfile missing = lock;
  missing.dependencies.pop_back();
  ASSERT_FALSE(lockfiles_match(lock, missing, error));
  Lockfile extra = lock;
  extra.dependencies.push_back({"other", "1.0.0", std::string(64, 'd')});
  ASSERT_FALSE(lockfiles_match(lock, extra, error));
  Lockfile version_changed = lock;
  version_changed.dependencies[0].version = "9.9.9";
  ASSERT_FALSE(lockfiles_match(lock, version_changed, error));
  Lockfile tree_changed = parsed;
  tree_changed.dependencies[0].tree_sha256 = std::string(64, 'e');
  ASSERT_FALSE(lockfiles_match(lock, tree_changed, error));
  Lockfile root_changed = lock;
  root_changed.root_tree_sha256 = std::string(64, 'f');
  ASSERT_FALSE(lockfiles_match(lock, root_changed, error));

  // Tampering with the lockfile footer is rejected by parse.
  std::string tampered = text;
  tampered[tampered.find("root_version=")] = 'X';
  Lockfile bad;
  ASSERT_FALSE(Lockfile::parse(tampered, bad, error));
  // Duplicate dependency names are rejected on serialization.
  Lockfile duplicate = lock;
  duplicate.dependencies.push_back({"utils", "0.3.0", std::string(64, '1')});
  ASSERT_FALSE(duplicate.to_text(text, error));
}
