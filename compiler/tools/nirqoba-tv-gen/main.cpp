// Untrusted NVE Phase 10 translation-validation bundle generator
// (`nirqoba-tv-gen`). Produces canonical NVE-TRANSFORM-V1 evidence from raw
// artifact bytes. This tool is NOT part of the trusted computing base; the
// independent `nirqoba-tv-check` re-hashes and re-parses everything.

#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "nirqoba/NVE/ProofCrypto.h"
#include "nirqoba/NVE/ProofIR.h"
#include "nirqoba/NVE/TVGenerator.h"
#include "nirqoba/NVE/TVSerializer.h"

namespace {

using namespace nirq::nve::tv;
using namespace nirq::nve::proof;

bool read_file_bytes(const std::string& path, std::size_t max_bytes,
                     std::string& out, bool& hit_limit, std::string& error) {
  hit_limit = false;
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  if (!in.is_open()) {
    error = "failed to open file: " + path;
    return false;
  }
  const std::streamoff end_pos = in.tellg();
  if (end_pos < 0) {
    error = "failed to determine file size: " + path;
    return false;
  }
  const auto size = static_cast<std::uint64_t>(end_pos);
  if (size > max_bytes) {
    hit_limit = true;
    error = "file exceeds configured byte limit (" + std::to_string(size) +
            " > " + std::to_string(max_bytes) + "): " + path;
    return false;
  }
  out.resize(static_cast<std::size_t>(size));
  in.seekg(0, std::ios::beg);
  if (size > 0 && !in.read(out.data(), static_cast<std::streamsize>(size))) {
    error = "failed to read file: " + path;
    return false;
  }
  return true;
}

void print_usage() {
  std::cerr
      << "Usage:\n"
      << "  nirqoba-tv-gen --transformation <name> --input <file>"
      << " --output <file> --spec-id <id> --spec-sha256 <hex>"
      << " [--producer <kind>] [--dep <bundle>]... [--out <bundle>]\n"
      << "  nirqoba-tv-gen --spec-hash <spec-file>\n\n"
      << "Transformations: ast-to-tir, tir-to-mlir, mlir-to-llvm-raw,\n"
      << "  llvm-optimize, llvm-to-object, object-to-executable\n";
}

}  // namespace

int main(int argc, char* argv[]) {
  if (argc >= 3 && std::string_view(argv[1]) == "--spec-hash") {
    std::string bytes;
    bool hit_limit = false;
    std::string error;
    if (!read_file_bytes(argv[2], 64 * 1024 * 1024, bytes, hit_limit, error)) {
      std::cerr << "error: " << error << "\n";
      return hit_limit ? 6 : 1;
    }
    std::cout << nirq::nve::proof::sha256_hex(bytes) << "\n";
    return 0;
  }

  TVGeneratorInput input;
  std::string transformation_text;
  std::string input_path;
  std::string output_path;
  std::string out_path;
  std::vector<std::string> dep_paths;
  bool have_spec_hash = false;

  for (int i = 1; i < argc; ++i) {
    const std::string_view arg = argv[i];
    auto next = [&](std::string& dest) -> bool {
      if (i + 1 >= argc) {
        std::cerr << "error: missing value for " << arg << "\n";
        return false;
      }
      dest = argv[++i];
      return true;
    };
    if (arg == "--transformation") {
      if (!next(transformation_text)) return 1;
    } else if (arg == "--input") {
      if (!next(input_path)) return 1;
    } else if (arg == "--output") {
      if (!next(output_path)) return 1;
    } else if (arg == "--spec-id") {
      if (!next(input.spec_id)) return 1;
    } else if (arg == "--spec-sha256") {
      if (!next(input.spec_sha256)) return 1;
      have_spec_hash = true;
    } else if (arg == "--producer") {
      if (!next(input.producer_kind)) return 1;
    } else if (arg == "--dep") {
      std::string dep;
      if (!next(dep)) return 1;
      dep_paths.push_back(std::move(dep));
    } else if (arg == "--out") {
      if (!next(out_path)) return 1;
    } else {
      std::cerr << "error: unknown option '" << arg << "'\n";
      print_usage();
      return 1;
    }
  }

  if (!parse_transformation(transformation_text, input.transformation)) {
    std::cerr << "error: missing or unknown --transformation\n";
    print_usage();
    return 1;
  }
  if (input_path.empty() || output_path.empty() || input.spec_id.empty() ||
      !have_spec_hash) {
    std::cerr << "error: --input, --output, --spec-id and --spec-sha256 are required\n";
    print_usage();
    return 1;
  }

  bool hit_limit = false;
  std::string error;
  if (!read_file_bytes(input_path, input.limits.max_artifact_bytes,
                       input.input_bytes, hit_limit, error)) {
    std::cerr << "error: " << error << "\n";
    return hit_limit ? 6 : 1;
  }
  if (!read_file_bytes(output_path, input.limits.max_artifact_bytes,
                       input.output_bytes, hit_limit, error)) {
    std::cerr << "error: " << error << "\n";
    return hit_limit ? 6 : 1;
  }
  for (const std::string& dep_path : dep_paths) {
    std::string bytes;
    if (!read_file_bytes(dep_path, input.limits.max_bundle_bytes, bytes,
                         hit_limit, error)) {
      std::cerr << "error: " << error << "\n";
      return hit_limit ? 6 : 1;
    }
    input.dependency_bundle_bytes.push_back(std::move(bytes));
  }

  const TVGeneratorResult result = generate_bundle(input);
  if (result.status != Status::Proven) {
    std::cerr << "error: bundle generation failed: " << result.error << "\n";
    return nirq::nve::proof::proof_status_exit_code(result.status);
  }

  if (out_path.empty()) {
    std::cout.write(result.bundle_bytes.data(),
                    static_cast<std::streamsize>(result.bundle_bytes.size()));
    std::cout.flush();
  } else {
    std::ofstream out(out_path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
      std::cerr << "error: failed to open output file: " << out_path << "\n";
      return 1;
    }
    out.write(result.bundle_bytes.data(),
              static_cast<std::streamsize>(result.bundle_bytes.size()));
    if (!out) {
      std::cerr << "error: failed to write output file: " << out_path << "\n";
      return 1;
    }
  }
  return 0;
}
