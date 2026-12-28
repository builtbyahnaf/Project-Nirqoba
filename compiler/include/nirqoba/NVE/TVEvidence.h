#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "nirqoba/NVE/ProofIR.h"

namespace nirq::nve::tv {

// Translation-validation outcomes reuse the Phase 9 proof-kernel vocabulary so
// tooling has one status/exit-code contract. "InvalidCertificate" means the
// evidence bundle or its binding to artifact bytes is invalid; it does not
// mean a mathematical proof step was checked.
using Status = proof::ProofStatus;

inline constexpr std::string_view kBundleFormatVersion = "NVE-TRANSFORM-V1";
inline constexpr int kTransformVersion = 1;
inline constexpr std::string_view kCheckerId = "nirqoba-tv-checker-v1";

enum class ArtifactKind {
  Ast,
  Tir,
  Mlir,
  LlvmRaw,
  LlvmOptimized,
  Object,
  Executable,
};

std::string_view artifact_kind_name(ArtifactKind kind);
bool parse_artifact_kind(std::string_view text, ArtifactKind& out);

enum class TransformationKind {
  AstToTir,
  TirToMlir,
  MlirToLlvmRaw,
  LlvmOptimize,
  LlvmToObject,
  ObjectToExecutable,
};

std::string_view transformation_name(TransformationKind kind);
bool parse_transformation(std::string_view text, TransformationKind& out);
ArtifactKind transformation_input_kind(TransformationKind kind);
ArtifactKind transformation_output_kind(TransformationKind kind);

enum class CheckKind {
  FunctionInventory,
  SignaturePreservation,
  VerificationObligations,
  ModuleQualification,
  EntryPoint,
  RuntimeGuards,
  ManifestIntegrity,
  CallGraphPreservation,
  DropLowering,
  ExportedSymbols,
  TargetAbi,
  ObjectSymbols,
  ExecutableStructure,
};

std::string_view check_kind_name(CheckKind kind);
bool parse_check_kind(std::string_view text, CheckKind& out);

// Fixed mandatory check set for a transformation. The checker rejects a
// bundle whose declared list is not exactly this canonical engine list.
std::vector<CheckKind> mandatory_checks(TransformationKind kind);

struct ArtifactDescriptor {
  ArtifactKind kind = ArtifactKind::Ast;
  std::string sha256;  // 64 lowercase hex characters.
  std::uint64_t size = 0;

  bool operator==(const ArtifactDescriptor& other) const;
};

struct TVBundle {
  std::string format_version = std::string(kBundleFormatVersion);
  TransformationKind transformation = TransformationKind::AstToTir;
  int transform_version = kTransformVersion;
  std::string spec_id;
  std::string spec_sha256;
  std::string producer_kind = "unknown";
  ArtifactDescriptor input;
  ArtifactDescriptor output;
  std::vector<CheckKind> required_checks;
  // Sorted unique SHA-256 digests of predecessor bundle files.
  std::vector<std::string> dependencies;
  std::string integrity_sha256;  // Verified by the serializer on load.
};

struct TVLimits {
  std::size_t max_bundle_bytes = 1024 * 1024;             // 1 MiB per bundle.
  std::size_t max_artifact_bytes = 64 * 1024 * 1024;      // 64 MiB per file.
  std::size_t max_artifacts = 64;
  std::size_t max_dependencies = 64;
  std::size_t max_dependency_depth = 16;
  std::size_t max_functions = 10000;
  std::size_t max_obligations = 10000;
  std::size_t max_symbols = 100000;
  std::size_t max_manifest_bytes = 1024 * 1024;           // 1 MiB manifest.
};

struct TVCheckResult {
  CheckKind kind = CheckKind::FunctionInventory;
  bool passed = false;
  std::string detail;
};

struct TVReport {
  Status status = Status::Unproven;
  std::string checker_id = std::string(kCheckerId);
  std::string transformation;
  std::string spec_id;
  std::string spec_sha256;
  ArtifactDescriptor input;
  ArtifactDescriptor output;
  std::string producer_kind;
  bool generator_trusted = false;  // Always false; producers are untrusted.
  std::vector<TVCheckResult> checks;
  std::vector<std::string> dependencies_used;
  std::vector<std::string> unresolved;
  std::vector<std::string> tcb_components;
  std::string detail;

  std::string format_text() const;
  std::string format_json() const;
};

const std::vector<std::string>& tcb_components();

}  // namespace nirq::nve::tv
