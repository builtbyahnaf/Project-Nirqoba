// Standalone independent NVE Phase 9 proof checker (`nirqoba-proof-check`).
//
// Trusted Computing Base (TCB): links ONLY `nirqoba_proof_kernel`
// (ProofCrypto, ProofIR, ProofSerializer, ProofChecker). Zero dependency on
// LLVM, MLIR, compiler Sema, ProofGenerator, or any AI tooling.
//
// Exit codes:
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
#include <sstream>
#include <string>
#include <string_view>

#include "nirqoba/NVE/ProofChecker.h"
#include "nirqoba/NVE/ProofCrypto.h"
#include "nirqoba/NVE/ProofIR.h"
#include "nirqoba/NVE/ProofSerializer.h"

namespace {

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
    error = "file exceeds max_cert_bytes limit (" + std::to_string(size) +
            " > " + std::to_string(max_bytes) + ")";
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
  std::size_t val = 0;
  const auto res = std::from_chars(text.data(), text.data() + text.size(), val);
  if (res.ec != std::errc{} || res.ptr != text.data() + text.size()) {
    return false;
  }
  out = val;
  return true;
}

void print_usage() {
  std::cerr
      << "Usage:\n"
      << "  nirqoba-proof-check verify <bundle.nveproof> [--json]"
      << " [--max-steps N] [--max-depth N] [--max-bytes N]"
      << " [--strict-assumptions] [--strict-axioms]\n"
      << "  nirqoba-proof-check hash <file>\n";
}

}  // namespace

int main(int argc, char* argv[]) {
  if (argc < 3) {
    print_usage();
    return 1;
  }

  const std::string_view command = argv[1];
  const std::string path = argv[2];

  if (command == "hash") {
    std::string bytes;
    bool hit_limit = false;
    std::string error;
    if (!read_file_bytes(path, 64 * 1024 * 1024, bytes, hit_limit, error)) {
      std::cerr << "error: " << error << "\n";
      return hit_limit ? proof_status_exit_code(ProofStatus::ResourceLimit) : 1;
    }
    std::cout << sha256_hex(bytes) << "\n";
    return 0;
  }

  if (command != "verify") {
    print_usage();
    return 1;
  }

  bool json_output = false;
  CheckerLimits limits;
  CheckerContext context;

  for (int i = 3; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if (arg == "--json") {
      json_output = true;
    } else if (arg == "--strict-assumptions") {
      context.require_explicit_assumption_allowlist = true;
    } else if (arg == "--strict-axioms") {
      context.require_explicit_axiom_allowlist = true;
    } else if (arg == "--max-steps" && i + 1 < argc) {
      if (!parse_size_arg(argv[++i], limits.max_steps)) {
        std::cerr << "error: invalid --max-steps value\n";
        return 1;
      }
    } else if (arg == "--max-depth" && i + 1 < argc) {
      if (!parse_size_arg(argv[++i], limits.max_prop_depth)) {
        std::cerr << "error: invalid --max-depth value\n";
        return 1;
      }
    } else if (arg == "--max-bytes" && i + 1 < argc) {
      if (!parse_size_arg(argv[++i], limits.max_cert_bytes)) {
        std::cerr << "error: invalid --max-bytes value\n";
        return 1;
      }
    } else {
      std::cerr << "error: unknown option '" << arg << "'\n";
      print_usage();
      return 1;
    }
  }

  std::string content;
  bool hit_limit = false;
  std::string io_error;
  if (!read_file_bytes(path, limits.max_cert_bytes, content, hit_limit,
                       io_error)) {
    if (hit_limit) {
      TrustReport report;
      report.status = ProofStatus::ResourceLimit;
      report.detail = io_error;
      report.tcb_components = {"ProofCrypto", "ProofIR", "ProofSerializer",
                               "ProofChecker"};
      std::cout << (json_output ? report.format_json() : report.format_text())
                << "\n";
      return proof_status_exit_code(ProofStatus::ResourceLimit);
    }
    std::cerr << "error: " << io_error << "\n";
    return 1;
  }

  ProofObligation obligation;
  ProofCertificate cert;
  std::string parse_error;
  const ProofStatus parse_status =
      deserialize_bundle(content, obligation, cert, limits, parse_error);
  if (parse_status != ProofStatus::Proven) {
    TrustReport report;
    report.status = parse_status;
    report.detail = parse_error;
    report.tcb_components = {"ProofCrypto", "ProofIR", "ProofSerializer",
                             "ProofChecker"};
    std::cout << (json_output ? report.format_json() : report.format_text())
              << "\n";
    return proof_status_exit_code(parse_status);
  }

  ProofChecker checker;
  const TrustReport report = checker.verify(obligation, cert, context, limits);
  std::cout << (json_output ? report.format_json() : report.format_text())
            << "\n";
  return proof_status_exit_code(report.status);
}
