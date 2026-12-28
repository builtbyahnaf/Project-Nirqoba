#include "nirqoba/NVE/TVGenerator.h"

#include <algorithm>
#include <set>

#include "nirqoba/NVE/ProofCrypto.h"
#include "nirqoba/NVE/TVSerializer.h"

namespace nirq::nve::tv {

TVGeneratorResult generate_bundle(const TVGeneratorInput& input) {
  TVGeneratorResult result;
  auto fail = [&](Status status, std::string error) {
    result.status = status;
    result.error = std::move(error);
    return result;
  };

  if (input.input_bytes.size() > input.limits.max_artifact_bytes ||
      input.output_bytes.size() > input.limits.max_artifact_bytes)
    return fail(Status::ResourceLimit, "artifact exceeds max_artifact_bytes");
  if (input.spec_id.empty() || input.spec_id.size() > 512)
    return fail(Status::InvalidCertificate,
                "spec_id must be nonempty and at most 512 bytes");
  if (!is_sha256_hex(input.spec_sha256))
    return fail(Status::InvalidCertificate,
                "spec_sha256 must be 64 lowercase hex characters");
  if (input.producer_kind.empty() || input.producer_kind.size() > 128)
    return fail(Status::InvalidCertificate,
                "producer_kind must be nonempty and at most 128 bytes");
  if (input.dependency_bundle_bytes.size() > input.limits.max_dependencies)
    return fail(Status::ResourceLimit,
                "dependency count exceeds max_dependencies");

  TVBundle bundle;
  bundle.transformation = input.transformation;
  bundle.transform_version = kTransformVersion;
  bundle.spec_id = input.spec_id;
  bundle.spec_sha256 = input.spec_sha256;
  bundle.producer_kind = input.producer_kind;

  bundle.input.kind = transformation_input_kind(input.transformation);
  bundle.input.sha256 = proof::sha256_hex(input.input_bytes);
  bundle.input.size = input.input_bytes.size();
  bundle.output.kind = transformation_output_kind(input.transformation);
  bundle.output.sha256 = proof::sha256_hex(input.output_bytes);
  bundle.output.size = input.output_bytes.size();
  bundle.required_checks = mandatory_checks(input.transformation);

  std::set<std::string> dependency_hashes;
  for (const std::string& dep : input.dependency_bundle_bytes) {
    if (dep.size() > input.limits.max_bundle_bytes)
      return fail(Status::ResourceLimit, "dependency bundle exceeds max_bundle_bytes");
    dependency_hashes.insert(proof::sha256_hex(dep));
  }
  bundle.dependencies.assign(dependency_hashes.begin(), dependency_hashes.end());

  result.bundle_bytes = serialize_bundle(bundle);
  if (result.bundle_bytes.size() > input.limits.max_bundle_bytes)
    return fail(Status::ResourceLimit, "serialized bundle exceeds max_bundle_bytes");
  result.status = Status::Proven;
  return result;
}

}  // namespace nirq::nve::tv
