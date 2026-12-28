#pragma once

#include <string>
#include <vector>

#include "nirqoba/NVE/TVEvidence.h"

namespace nirq::nve::tv {

// Artifact bytes supplied to the checker. When claimed_sha256 is nonempty it
// must be lowercase SHA-256 hex and must match the supplied bytes; a mismatch
// is stale/invalid evidence (InvalidCertificate), never a missing artifact.
struct TVArtifactInput {
  std::string claimed_sha256;
  std::string bytes;
};

struct TVCheckRequest {
  std::string bundle_bytes;  // Top NVE-TRANSFORM-V1 bundle.
  std::vector<TVArtifactInput> artifacts;
  // Predecessor evidence bundles referenced by document digest.
  std::vector<std::string> dependency_bundles;
  TVLimits limits;
};

// Independently validates one translation-validation bundle, its artifact
// bindings, all mandatory boundary checks, and recursively verifies
// predecessor bundles. The generator is never trusted.
TVReport check_evidence(const TVCheckRequest& request);

}  // namespace nirq::nve::tv
