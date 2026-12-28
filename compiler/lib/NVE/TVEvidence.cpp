#include "nirqoba/NVE/TVEvidence.h"

#include <algorithm>
#include <sstream>

namespace nirq::nve::tv {
namespace {

std::string json_escape(std::string_view text) {
  std::string out;
  out.reserve(text.size() + 8);
  for (unsigned char ch : text) {
    switch (ch) {
    case '"': out += "\\\""; break;
    case '\\': out += "\\\\"; break;
    case '\n': out += "\\n"; break;
    case '\r': out += "\\r"; break;
    case '\t': out += "\\t"; break;
    default:
      if (ch < 0x20) {
        static const char* hex = "0123456789abcdef";
        out += "\\u00";
        out.push_back(hex[(ch >> 4) & 0xf]);
        out.push_back(hex[ch & 0xf]);
      } else {
        out.push_back(static_cast<char>(ch));
      }
    }
  }
  return out;
}

std::string json_string(std::string_view text) {
  return "\"" + json_escape(text) + "\"";
}

const char* kArtifactNames[] = {
    "ast", "tir", "mlir", "llvm-raw", "llvm-optimized", "object", "executable"};
const char* kTransformNames[] = {
    "ast-to-tir", "tir-to-mlir", "mlir-to-llvm-raw", "llvm-optimize",
    "llvm-to-object", "object-to-executable"};
const char* kCheckNames[] = {
    "function-inventory", "signature-preservation", "verification-obligations",
    "module-qualification", "entry-point", "runtime-guards",
    "manifest-integrity", "call-graph-preservation", "drop-lowering",
    "exported-symbols", "target-abi", "object-symbols",
    "executable-structure"};

}  // namespace

std::string_view artifact_kind_name(ArtifactKind kind) {
  const auto index = static_cast<std::size_t>(kind);
  if (index < sizeof(kArtifactNames) / sizeof(kArtifactNames[0]))
    return kArtifactNames[index];
  return "unknown";
}

bool parse_artifact_kind(std::string_view text, ArtifactKind& out) {
  for (std::size_t i = 0; i < sizeof(kArtifactNames) / sizeof(kArtifactNames[0]); ++i) {
    if (text == kArtifactNames[i]) {
      out = static_cast<ArtifactKind>(i);
      return true;
    }
  }
  return false;
}

std::string_view transformation_name(TransformationKind kind) {
  const auto index = static_cast<std::size_t>(kind);
  if (index < sizeof(kTransformNames) / sizeof(kTransformNames[0]))
    return kTransformNames[index];
  return "unknown";
}

bool parse_transformation(std::string_view text, TransformationKind& out) {
  for (std::size_t i = 0; i < sizeof(kTransformNames) / sizeof(kTransformNames[0]); ++i) {
    if (text == kTransformNames[i]) {
      out = static_cast<TransformationKind>(i);
      return true;
    }
  }
  return false;
}

ArtifactKind transformation_input_kind(TransformationKind kind) {
  switch (kind) {
  case TransformationKind::AstToTir: return ArtifactKind::Ast;
  case TransformationKind::TirToMlir: return ArtifactKind::Tir;
  case TransformationKind::MlirToLlvmRaw: return ArtifactKind::Mlir;
  case TransformationKind::LlvmOptimize: return ArtifactKind::LlvmRaw;
  case TransformationKind::LlvmToObject: return ArtifactKind::LlvmOptimized;
  case TransformationKind::ObjectToExecutable: return ArtifactKind::Object;
  }
  return ArtifactKind::Ast;
}

ArtifactKind transformation_output_kind(TransformationKind kind) {
  switch (kind) {
  case TransformationKind::AstToTir: return ArtifactKind::Tir;
  case TransformationKind::TirToMlir: return ArtifactKind::Mlir;
  case TransformationKind::MlirToLlvmRaw: return ArtifactKind::LlvmRaw;
  case TransformationKind::LlvmOptimize: return ArtifactKind::LlvmOptimized;
  case TransformationKind::LlvmToObject: return ArtifactKind::Object;
  case TransformationKind::ObjectToExecutable: return ArtifactKind::Executable;
  }
  return ArtifactKind::Tir;
}

std::string_view check_kind_name(CheckKind kind) {
  const auto index = static_cast<std::size_t>(kind);
  if (index < sizeof(kCheckNames) / sizeof(kCheckNames[0]))
    return kCheckNames[index];
  return "unknown";
}

bool parse_check_kind(std::string_view text, CheckKind& out) {
  for (std::size_t i = 0; i < sizeof(kCheckNames) / sizeof(kCheckNames[0]); ++i) {
    if (text == kCheckNames[i]) {
      out = static_cast<CheckKind>(i);
      return true;
    }
  }
  return false;
}

std::vector<CheckKind> mandatory_checks(TransformationKind kind) {
  using C = CheckKind;
  switch (kind) {
  case TransformationKind::AstToTir:
    return {C::FunctionInventory, C::SignaturePreservation,
            C::VerificationObligations, C::ModuleQualification, C::EntryPoint};
  case TransformationKind::TirToMlir:
    return {C::FunctionInventory, C::SignaturePreservation,
            C::VerificationObligations, C::RuntimeGuards, C::ManifestIntegrity,
            C::CallGraphPreservation, C::DropLowering, C::EntryPoint};
  case TransformationKind::MlirToLlvmRaw:
    return {C::FunctionInventory, C::SignaturePreservation,
            C::VerificationObligations, C::RuntimeGuards, C::ManifestIntegrity,
            C::CallGraphPreservation, C::EntryPoint};
  case TransformationKind::LlvmOptimize:
    return {C::ManifestIntegrity, C::ExportedSymbols, C::SignaturePreservation,
            C::RuntimeGuards, C::TargetAbi, C::EntryPoint};
  case TransformationKind::LlvmToObject:
    return {C::ObjectSymbols, C::TargetAbi, C::RuntimeGuards,
            C::ExportedSymbols};
  case TransformationKind::ObjectToExecutable:
    return {C::ExecutableStructure, C::TargetAbi, C::RuntimeGuards,
            C::EntryPoint};
  }
  return {};
}

bool ArtifactDescriptor::operator==(const ArtifactDescriptor& other) const {
  return kind == other.kind && sha256 == other.sha256 && size == other.size;
}

const std::vector<std::string>& tcb_components() {
  static const std::vector<std::string> components = {
      "nirqoba-tv-check",
      "nirqoba_tv_kernel (TVEvidence, TVSerializer, TVArtifacts, TVChecker)",
      "nirqoba_proof_kernel (ProofCrypto, status vocabulary)",
      "supported-subset semantics and fixed mandatory check table",
  };
  return components;
}

std::string TVReport::format_text() const {
  std::ostringstream out;
  out << "status: " << proof::proof_status_name(status) << "\n";
  out << "checker_id: " << checker_id << "\n";
  out << "transformation: " << transformation << "\n";
  out << "spec_id: " << spec_id << "\n";
  out << "spec_sha256: " << spec_sha256 << "\n";
  out << "input: " << artifact_kind_name(input.kind) << " " << input.sha256
      << " " << input.size << "\n";
  out << "output: " << artifact_kind_name(output.kind) << " " << output.sha256
      << " " << output.size << "\n";
  out << "producer_kind: " << producer_kind << "\n";
  out << "generator_trusted: false\n";
  for (const TVCheckResult& check : checks) {
    out << "check: " << check_kind_name(check.kind) << " "
        << (check.passed ? "passed" : "failed");
    if (!check.detail.empty()) out << " - " << check.detail;
    out << "\n";
  }
  for (const std::string& dep : dependencies_used)
    out << "dependency: " << dep << "\n";
  for (const std::string& item : unresolved)
    out << "unresolved: " << item << "\n";
  out << "trusted_components:";
  for (const std::string& component : tcb_components)
    out << " [" << component << "]";
  out << "\n";
  if (!detail.empty()) out << "detail: " << detail << "\n";
  return out.str();
}

std::string TVReport::format_json() const {
  std::ostringstream out;
  out << "{\"status\":" << json_string(proof::proof_status_name(status));
  out << ",\"exit_code\":" << proof::proof_status_exit_code(status);
  out << ",\"checker_id\":" << json_string(checker_id);
  out << ",\"transformation\":" << json_string(transformation);
  out << ",\"spec_id\":" << json_string(spec_id);
  out << ",\"spec_sha256\":" << json_string(spec_sha256);
  out << ",\"input\":{\"kind\":" << json_string(artifact_kind_name(input.kind))
      << ",\"sha256\":" << json_string(input.sha256)
      << ",\"size\":" << input.size << "}";
  out << ",\"output\":{\"kind\":" << json_string(artifact_kind_name(output.kind))
      << ",\"sha256\":" << json_string(output.sha256)
      << ",\"size\":" << output.size << "}";
  out << ",\"producer_kind\":" << json_string(producer_kind);
  out << ",\"generator_trusted\":false";
  out << ",\"checks\":[";
  for (std::size_t i = 0; i < checks.size(); ++i) {
    if (i) out << ",";
    out << "{\"name\":" << json_string(check_kind_name(checks[i].kind))
        << ",\"passed\":" << (checks[i].passed ? "true" : "false")
        << ",\"detail\":" << json_string(checks[i].detail) << "}";
  }
  out << "],\"dependencies\":[";
  for (std::size_t i = 0; i < dependencies_used.size(); ++i) {
    if (i) out << ",";
    out << json_string(dependencies_used[i]);
  }
  out << "],\"unresolved\":[";
  for (std::size_t i = 0; i < unresolved.size(); ++i) {
    if (i) out << ",";
    out << json_string(unresolved[i]);
  }
  out << "],\"trusted_components\":[";
  for (std::size_t i = 0; i < tcb_components.size(); ++i) {
    if (i) out << ",";
    out << json_string(tcb_components[i]);
  }
  out << "],\"detail\":" << json_string(detail) << "}";
  return out.str();
}

}  // namespace nirq::nve::tv
