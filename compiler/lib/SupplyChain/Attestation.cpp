#include "nirqoba/SupplyChain/Attestation.h"

#include <set>
#include <string>

#include "nirqoba/NVE/ProofCrypto.h"
#include "nirqoba/SupplyChain/Canonical.h"

namespace nirq::supplychain {
namespace {

using nirq::nve::proof::constant_time_equal;

bool bounded_text(std::string_view text, std::size_t max_len) {
  if (text.empty() || text.size() > max_len) return false;
  for (const unsigned char ch : text) {
    if (ch < 0x20u || ch == 0x7fu) return false;
  }
  return true;
}

}  // namespace

bool Attestation::to_text(std::string& out, std::string& error) const {
  out.clear();
  error.clear();
  if (format_version != "1") {
    error = "unsupported attestation format version";
    return false;
  }
  if (!bounded_text(artifact_name, 256)) {
    error = "attestation requires an artifact name";
    return false;
  }
  if (!is_sha256_hex(artifact_sha256) || !is_sha256_hex(provenance_sha256)) {
    error = "attestation requires SHA-256 digests for artifact and provenance";
    return false;
  }
  if (!bounded_text(tool_name, 64) || !bounded_text(tool_version, 128)) {
    error = "attestation requires tool name and version";
    return false;
  }
  if (reproducibility != "not-verified") {
    error = "reproducibility must be reported as 'not-verified'";
    return false;
  }
  CanonicalWriter writer(kAttestationHeader);
  writer.add("format_version", format_version);
  writer.add("artifact_name", artifact_name);
  writer.add("artifact_sha256", artifact_sha256);
  writer.add("artifact_size", std::to_string(artifact_size));
  writer.add("provenance_sha256", provenance_sha256);
  writer.add("provenance_size", std::to_string(provenance_size));
  writer.add("tool_name", tool_name);
  writer.add("tool_version", tool_version);
  writer.add("reproducibility", reproducibility);
  if (!writer.ok()) {
    error = "attestation exceeds canonical document bounds";
    return false;
  }
  out = writer.finish();
  return true;
}

bool Attestation::parse(std::string_view text, Attestation& out,
                        std::string& error) {
  out = Attestation{};
  error.clear();
  static const std::set<std::string> kAllowed = {
      "format_version",    "artifact_name",    "artifact_sha256",
      "artifact_size",     "provenance_sha256", "provenance_size",
      "tool_name",         "tool_version",     "reproducibility",
  };
  CanonicalObject object;
  if (!object.parse(text, std::string(kAttestationHeader), kAllowed, error)) {
    return false;
  }
  std::string artifact_size_text;
  std::string provenance_size_text;
  if (!object.required("format_version", out.format_version, error) ||
      !object.required("artifact_name", out.artifact_name, error) ||
      !object.required("artifact_sha256", out.artifact_sha256, error) ||
      !object.required("artifact_size", artifact_size_text, error) ||
      !object.required("provenance_sha256", out.provenance_sha256, error) ||
      !object.required("provenance_size", provenance_size_text, error) ||
      !object.required("tool_name", out.tool_name, error) ||
      !object.required("tool_version", out.tool_version, error) ||
      !object.required("reproducibility", out.reproducibility, error)) {
    return false;
  }
  auto parse_size = [&](const std::string& value, std::uint64_t& target) {
    if (value.empty() || (value.size() > 1 && value[0] == '0') ||
        !parse_uint64_decimal(value, target)) {
      error = "non-canonical size field in attestation";
      return false;
    }
    return true;
  };
  if (!parse_size(artifact_size_text, out.artifact_size) ||
      !parse_size(provenance_size_text, out.provenance_size)) {
    return false;
  }
  std::string canonical;
  Attestation normalized = out;
  if (!normalized.to_text(canonical, error)) return false;
  if (canonical != object.canonical_text()) {
    if (error.empty()) error = "attestation document is not canonical";
    return false;
  }
  return true;
}

bool Attestation::content_digest(FileDigest& out, std::string& error) const {
  std::string text;
  if (!to_text(text, error)) return false;
  return digest_bytes(text, out);
}

bool create_attestation(const BuildProvenance& provenance,
                        std::string_view provenance_text,
                        const std::string& artifact_name,
                        const FileDigest& artifact_digest, Attestation& out,
                        std::string& error) {
  out = Attestation{};
  error.clear();
  std::string canonical_provenance;
  if (!provenance.to_text(canonical_provenance, error)) return false;
  if (canonical_provenance != provenance_text) {
    error = "provenance text is not the canonical form of the record";
    return false;
  }
  if (!constant_time_equal(provenance.artifact_sha256, artifact_digest.sha256) ||
      provenance.artifact_size != artifact_digest.size_bytes) {
    error = "artifact digest does not match the provenance artifact binding";
    return false;
  }
  FileDigest provenance_digest;
  if (!digest_bytes(provenance_text, provenance_digest)) {
    error = "cannot hash provenance text";
    return false;
  }
  out.format_version = "1";
  out.artifact_name = artifact_name;
  out.artifact_sha256 = artifact_digest.sha256;
  out.artifact_size = artifact_digest.size_bytes;
  out.provenance_sha256 = provenance_digest.sha256;
  out.provenance_size = provenance_digest.size_bytes;
  out.tool_name = provenance.compiler_name;
  out.tool_version = provenance.compiler_version;
  out.reproducibility = "not-verified";
  std::string text;
  if (!out.to_text(text, error)) return false;
  return true;
}

bool verify_attestation(const Attestation& attestation,
                        std::string_view provenance_text,
                        const FileDigest& artifact_digest,
                        std::string& error) {
  error.clear();
  if (attestation.format_version != "1" ||
      attestation.reproducibility != "not-verified") {
    error = "unsupported or non-canonical attestation fields";
    return false;
  }
  if (!constant_time_equal(attestation.artifact_sha256,
                           artifact_digest.sha256) ||
      attestation.artifact_size != artifact_digest.size_bytes) {
    error = "artifact digest does not match the attestation";
    return false;
  }
  FileDigest provenance_digest;
  if (!digest_bytes(provenance_text, provenance_digest)) {
    error = "cannot hash provenance text";
    return false;
  }
  if (!constant_time_equal(attestation.provenance_sha256,
                           provenance_digest.sha256) ||
      attestation.provenance_size != provenance_digest.size_bytes) {
    error = "provenance digest does not match the attestation";
    return false;
  }
  BuildProvenance provenance;
  if (!BuildProvenance::parse(provenance_text, provenance, error)) {
    error = "provenance is invalid: " + error;
    return false;
  }
  if (!constant_time_equal(provenance.artifact_sha256,
                           attestation.artifact_sha256) ||
      provenance.artifact_size != attestation.artifact_size) {
    error = "attestation artifact binding disagrees with provenance";
    return false;
  }
  if (provenance.compiler_name != attestation.tool_name ||
      provenance.compiler_version != attestation.tool_version) {
    error = "attestation tool identity disagrees with provenance";
    return false;
  }
  return true;
}

}  // namespace nirq::supplychain
