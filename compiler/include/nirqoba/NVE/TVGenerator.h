#pragma once

#include <string>
#include <vector>

#include "nirqoba/NVE/TVEvidence.h"

namespace nirq::nve::tv {

// UNTRUSTED producer-side helper. It computes artifact digests/sizes and the
// fixed mandatory check list, then serializes a canonical bundle. Nothing here
// is part of the trusted checker; the checker re-hashes and re-parses every
// byte supplied to it and never relies on this generator.
struct TVGeneratorInput {
  TransformationKind transformation = TransformationKind::AstToTir;
  std::string spec_id;
  std::string spec_sha256;
  std::string producer_kind = "nirqoba-tv-gen";
  std::string input_bytes;
  std::string output_bytes;
  std::vector<std::string> dependency_bundle_bytes;
  TVLimits limits;
};

struct TVGeneratorResult {
  Status status = Status::Proven;
  std::string bundle_bytes;
  std::string error;
};

TVGeneratorResult generate_bundle(const TVGeneratorInput& input);

}  // namespace nirq::nve::tv
