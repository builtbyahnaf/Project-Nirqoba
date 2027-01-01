// NVE 1.193-beta compiler-only policy unit tests: default/source names,
// mode parsing, CLI flag parsing and [nve] manifest policy parsing.

#include "test_harness.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/NVE/Policy.h"
#include "nirqoba/Project/Manifest.h"

using namespace nirq;
using namespace nirq::nve;

namespace {

struct TempProject {
  std::filesystem::path root;

  TempProject() {
    const auto stamp = std::chrono::steady_clock::now()
                           .time_since_epoch()
                           .count();
    root = std::filesystem::temp_directory_path() /
           ("nirqoba_nve_policy_test_" + std::to_string(stamp));
    std::filesystem::create_directories(root);
  }

  ~TempProject() {
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
  }

  void write_manifest(const std::string& text) const {
    std::ofstream out(root / "Nirqoba.toml", std::ios::binary | std::ios::trunc);
    out << text;
  }
};

const char* kBaseManifest =
    "[package]\n"
    "name = \"nve_policy_test\"\n"
    "version = \"0.1.0\"\n"
    "\n"
    "[bin]\n"
    "name = \"nve_policy_test\"\n"
    "path = \"src/main.nrqba\"\n";

}  // namespace

TEST(NvePolicy, DefaultsAndNames) {
  NvePolicy policy;
  ASSERT_TRUE(policy.mode == NvePolicyMode::Advisory);
  ASSERT_TRUE(policy.source == NvePolicySource::Default);

  ASSERT_EQ(std::string(nve_policy_mode_name(NvePolicyMode::Advisory)),
            std::string("advisory"));
  ASSERT_EQ(std::string(nve_policy_mode_name(NvePolicyMode::Enforce)),
            std::string("enforce"));
  ASSERT_EQ(std::string(nve_policy_source_name(NvePolicySource::Default)),
            std::string("default"));
  ASSERT_EQ(std::string(nve_policy_source_name(NvePolicySource::Manifest)),
            std::string("manifest"));
  ASSERT_EQ(std::string(nve_policy_source_name(NvePolicySource::CommandLine)),
            std::string("command-line"));
}

TEST(NvePolicy, ModeParsingIsCaseInsensitiveAndStrict) {
  NvePolicyMode mode = NvePolicyMode::Enforce;
  ASSERT_TRUE(parse_nve_policy_mode("advisory", mode));
  ASSERT_TRUE(mode == NvePolicyMode::Advisory);
  ASSERT_TRUE(parse_nve_policy_mode("ENFORCE", mode));
  ASSERT_TRUE(mode == NvePolicyMode::Enforce);
  ASSERT_TRUE(parse_nve_policy_mode("Advisory", mode));
  ASSERT_TRUE(mode == NvePolicyMode::Advisory);

  // A failed parse leaves the existing mode untouched.
  ASSERT_TRUE(!parse_nve_policy_mode("bogus", mode));
  ASSERT_TRUE(mode == NvePolicyMode::Advisory);
  ASSERT_TRUE(!parse_nve_policy_mode("", mode));
}

TEST(NvePolicy, FlagSetsCommandLineSourceAndExactError) {
  NvePolicy policy;
  std::string error;
  ASSERT_TRUE(parse_nve_policy_flag("enforce", policy, error));
  ASSERT_TRUE(policy.mode == NvePolicyMode::Enforce);
  ASSERT_TRUE(policy.source == NvePolicySource::CommandLine);
  ASSERT_TRUE(error.empty());

  NvePolicy invalid;
  std::string invalid_error;
  ASSERT_TRUE(!parse_nve_policy_flag("bogus", invalid, invalid_error));
  ASSERT_EQ(invalid_error,
            std::string("invalid NVE policy 'bogus'; expected advisory or enforce"));
  // The rejected flag must not change the policy it was handed.
  ASSERT_TRUE(invalid.mode == NvePolicyMode::Advisory);
  ASSERT_TRUE(invalid.source == NvePolicySource::Default);
  ASSERT_TRUE(!parse_nve_policy_flag("", invalid, invalid_error));
  ASSERT_EQ(invalid_error,
            std::string("invalid NVE policy ''; expected advisory or enforce"));
}

TEST(NvePolicy, ManifestPolicyParsesAdvisoryAndEnforce) {
  TempProject advisory;
  advisory.write_manifest(std::string(kBaseManifest) +
                          "\n[nve]\npolicy = \"advisory\"\n");
  DiagnosticEngine advisory_diag;
  Manifest advisory_manifest;
  ASSERT_TRUE(load_manifest(advisory.root, advisory_manifest, advisory_diag));
  ASSERT_FALSE(advisory_diag.has_errors());
  ASSERT_TRUE(advisory_manifest.has_nve_policy);
  ASSERT_TRUE(advisory_manifest.nve_policy == NvePolicyMode::Advisory);

  TempProject enforce;
  enforce.write_manifest(std::string(kBaseManifest) +
                         "\n[nve]\npolicy = \"enforce\"\n");
  DiagnosticEngine enforce_diag;
  Manifest enforce_manifest;
  ASSERT_TRUE(load_manifest(enforce.root, enforce_manifest, enforce_diag));
  ASSERT_FALSE(enforce_diag.has_errors());
  ASSERT_TRUE(enforce_manifest.has_nve_policy);
  ASSERT_TRUE(enforce_manifest.nve_policy == NvePolicyMode::Enforce);
}

TEST(NvePolicy, ManifestWithoutNveSectionKeepsDefault) {
  TempProject project;
  project.write_manifest(kBaseManifest);
  DiagnosticEngine diag;
  Manifest manifest;
  ASSERT_TRUE(load_manifest(project.root, manifest, diag));
  ASSERT_FALSE(diag.has_errors());
  ASSERT_TRUE(!manifest.has_nve_policy);
  ASSERT_TRUE(manifest.nve_policy == NvePolicyMode::Advisory);
}

TEST(NvePolicy, S13ManifestPolicyCaseInsensitiveAndFlagWhitespaceStrict) {
  TempProject project;
  project.write_manifest(std::string(kBaseManifest) +
                         "\n[nve]\npolicy = \"EnFoRcE\"\n");
  DiagnosticEngine diag;
  Manifest manifest;
  ASSERT_TRUE(load_manifest(project.root, manifest, diag));
  ASSERT_FALSE(diag.has_errors());
  ASSERT_TRUE(manifest.has_nve_policy);
  ASSERT_TRUE(manifest.nve_policy == NvePolicyMode::Enforce);

  NvePolicy flag;
  std::string error;
  ASSERT_TRUE(parse_nve_policy_flag("AdViSoRy", flag, error));
  ASSERT_TRUE(flag.mode == NvePolicyMode::Advisory);
  ASSERT_TRUE(flag.source == NvePolicySource::CommandLine);
  ASSERT_TRUE(error.empty());
  NvePolicy untouched;
  ASSERT_TRUE(!parse_nve_policy_flag(" enforce", untouched, error));
  ASSERT_EQ(error,
            std::string("invalid NVE policy ' enforce'; expected advisory or "
                        "enforce"));
  ASSERT_TRUE(untouched.mode == NvePolicyMode::Advisory);
  ASSERT_TRUE(untouched.source == NvePolicySource::Default);
}

TEST(NvePolicy, ManifestInvalidPolicyReportsNRQ5011) {
  TempProject project;
  project.write_manifest(std::string(kBaseManifest) +
                         "\n[nve]\npolicy = \"bogus\"\n");
  DiagnosticEngine diag;
  Manifest manifest;
  ASSERT_TRUE(!load_manifest(project.root, manifest, diag));
  ASSERT_TRUE(diag.has_errors());
  bool found = false;
  for (const Diagnostic& diagnostic : diag.diagnostics()) {
    if (diagnostic.code == "NRQ5011" &&
        diagnostic.message.find("invalid [nve] policy 'bogus'; expected "
                                "advisory or enforce") != std::string::npos)
      found = true;
  }
  ASSERT_TRUE(found);
  ASSERT_TRUE(!manifest.has_nve_policy);
}
