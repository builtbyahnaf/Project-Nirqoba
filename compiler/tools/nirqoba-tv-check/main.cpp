// Standalone independent NVE Phase 10 translation-validation checker
// (`nirqoba-tv-check`).
//
// Trusted Computing Base: links ONLY `nirqoba_tv_kernel` (TVEvidence,
// TVSerializer, TVArtifacts, TVChecker) and `nirqoba_proof_kernel` (SHA-256 and
// status/exit-code vocabulary). Zero dependency on LLVM, MLIR, the compiler
// front end/lowering, the generator, or any AI tooling.
//
// Exit codes (shared with the Phase 9 proof checker):
//   0 = Proven
//   1 = CLI usage / file I/O error
//   2 = Disproven
//   3 = Unproven
//   4 = Unsupported
//   5 = InvalidCertificate
//   6 = ResourceLimit

#include <charconv>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "nirqoba/NVE/ProofCrypto.h"
#include "nirqoba/NVE/ProofIR.h"
#include "nirqoba/NVE/TVChecker.h"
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

bool parse_size_arg(std::string_view text, std::size_t& out) {
  if (text.empty()) return false;
  std::size_t value = 0;
  const auto res = std::from_chars(text.data(), text.data() + text.size(), value);
  if (res.ec != std::errc{} || res.ptr != text.data() + text.size()) return false;
  out = value;
  return true;
}

void print_usage() {
  std::cerr
      << "Usage:\n"
      << "  nirqoba-tv-check verify <bundle.nvetv>"
      << " [--artifact [sha=]path]... [--input path] [--output path]"
      << " [--dep bundle.nvetv]... [--json] [--max-bytes N]"
      << " [--max-artifact-bytes N] [--max-dependencies N] [--max-depth N]\n"
      << "  nirqoba-tv-check hash <file>\n";
}

int emit_report(const TVReport& report, bool json_output) {
  if (json_output)
    std::cout << report.format_json() << "\n";
  else
    std::cout << report.format_text();
  return nirq::nve::proof::proof_status_exit_code(report.status);
}

}  // namespace

int main(int argc, char* argv[]) {
  if (argc < 3) {
    print_usage();
    return 1;
  }

  const std::string_view command = argv[1];
  if (command == "hash") {
    std::string bytes;
    bool hit_limit = false;
    std::string error;
    if (!read_file_bytes(argv[2], 64 * 1024 * 1024, bytes, hit_limit, error)) {
      std::cerr << "error: " << error << "\n";
      return hit_limit ? nirq::nve::proof::proof_status_exit_code(Status::ResourceLimit) : 1;
    }
    std::cout << nirq::nve::proof::sha256_hex(bytes) << "\n";
    return 0;
  }
  if (command != "verify") {
    print_usage();
    return 1;
  }

  const std::string bundle_path = argv[2];
  bool json_output = false;
  TVLimits limits;
  std::vector<std::string> artifact_args;
  std::vector<std::string> dependency_paths;
  std::string input_path;
  std::string output_path;

  for (int i = 3; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if (arg == "--json") {
      json_output = true;
    } else if (arg == "--artifact" && i + 1 < argc) {
      artifact_args.emplace_back(argv[++i]);
    } else if (arg == "--input" && i + 1 < argc) {
      input_path = argv[++i];
    } else if (arg == "--output" && i + 1 < argc) {
      output_path = argv[++i];
    } else if (arg == "--dep" && i + 1 < argc) {
      dependency_paths.emplace_back(argv[++i]);
    } else if (arg == "--max-bytes" && i + 1 < argc) {
      if (!parse_size_arg(argv[++i], limits.max_bundle_bytes)) {
        std::cerr << "error: invalid --max-bytes value\n";
        return 1;
      }
    } else if (arg == "--max-artifact-bytes" && i + 1 < argc) {
      if (!parse_size_arg(argv[++i], limits.max_artifact_bytes)) {
        std::cerr << "error: invalid --max-artifact-bytes value\n";
        return 1;
      }
    } else if (arg == "--max-dependencies" && i + 1 < argc) {
      if (!parse_size_arg(argv[++i], limits.max_dependencies)) {
        std::cerr << "error: invalid --max-dependencies value\n";
        return 1;
      }
    } else if (arg == "--max-depth" && i + 1 < argc) {
      if (!parse_size_arg(argv[++i], limits.max_dependency_depth)) {
        std::cerr << "error: invalid --max-depth value\n";
        return 1;
      }
    } else {
      std::cerr << "error: unknown option '" << arg << "'\n";
      print_usage();
      return 1;
    }
  }

  TVCheckRequest request;
  request.limits = limits;
  std::string error;

  {
    bool bundle_hit_limit = false;
    std::string bundle_error;
    if (!read_file_bytes(bundle_path, limits.max_bundle_bytes,
                         request.bundle_bytes, bundle_hit_limit,
                         bundle_error)) {
      if (bundle_hit_limit) {
        TVReport report;
        report.status = Status::ResourceLimit;
        report.detail = "top bundle exceeds max_bundle_bytes";
        return emit_report(report, json_output);
      }
      std::cerr << "error: " << bundle_error << "\n";
      return 1;
    }
  }

  // Discover the top bundle's declared descriptors so --input/--output bind
  // their files to the expected digests. Sizes are checked with a generous
  // bundle limit first; the checker performs the authoritative parse.
  TVLimits probe_limits = limits;
  TVBundle top;
  std::string top_error;
  const bool top_parsed =
      deserialize_bundle(request.bundle_bytes, top, probe_limits, top_error) ==
      Status::Proven;

  int artifact_failure_exit = 0;
  auto add_artifact_file = [&](const std::string& path,
                               const std::string& claimed_sha) -> bool {
    std::string bytes;
    bool hit_limit = false;
    std::string read_error;
    if (!read_file_bytes(path, limits.max_artifact_bytes, bytes, hit_limit,
                         read_error)) {
      if (hit_limit) {
        TVReport report;
        report.status = Status::ResourceLimit;
        report.detail = read_error;
        artifact_failure_exit = emit_report(report, json_output);
      } else {
        std::cerr << "error: " << read_error << "\n";
        artifact_failure_exit = 1;
      }
      return false;
    }
    TVArtifactInput artifact;
    artifact.claimed_sha256 = claimed_sha;
    artifact.bytes = std::move(bytes);
    request.artifacts.push_back(std::move(artifact));
    return true;
  };

  if (!input_path.empty()) {
    if (!add_artifact_file(input_path, top_parsed ? top.input.sha256 : ""))
      return artifact_failure_exit;
  }
  if (!output_path.empty()) {
    if (!add_artifact_file(output_path, top_parsed ? top.output.sha256 : ""))
      return artifact_failure_exit;
  }

  for (const std::string& arg : artifact_args) {
    std::string path = arg;
    std::string claimed;
    if (arg.size() > 65 && arg[64] == '=' &&
        is_sha256_hex(std::string_view(arg).substr(0, 64))) {
      claimed = arg.substr(0, 64);
      path = arg.substr(65);
    }
    std::string bytes;
    bool hit_limit = false;
    std::string read_error;
    if (!read_file_bytes(path, limits.max_artifact_bytes, bytes, hit_limit,
                         read_error)) {
      TVReport report;
      report.status = hit_limit ? Status::ResourceLimit : Status::Unproven;
      report.detail = read_error;
      // Distinguish an unreadable supplied artifact from a missing artifact:
      // I/O failure is a CLI error, an oversized file is a resource limit.
      if (!hit_limit) {
        std::cerr << "error: " << read_error << "\n";
        return 1;
      }
      return emit_report(report, json_output);
    }
    TVArtifactInput artifact;
    artifact.claimed_sha256 = claimed;
    artifact.bytes = std::move(bytes);
    request.artifacts.push_back(std::move(artifact));
  }

  for (const std::string& dep_path : dependency_paths) {
    std::string bytes;
    bool hit_limit = false;
    std::string read_error;
    if (!read_file_bytes(dep_path, limits.max_bundle_bytes, bytes, hit_limit,
                         read_error)) {
      TVReport report;
      report.status = hit_limit ? Status::ResourceLimit : Status::Unproven;
      report.detail = read_error;
      if (!hit_limit) {
        std::cerr << "error: " << read_error << "\n";
        return 1;
      }
      return emit_report(report, json_output);
    }
    request.dependency_bundles.push_back(std::move(bytes));
  }

  const TVReport report = check_evidence(request);
  return emit_report(report, json_output);
}
