// Standalone NVE Phase 12 verifier CLI: `nirqoba-dep-check`.
//
// Linked only to `nirqoba_dep_trust_kernel` and `nirqoba_proof_kernel` (no
// LLVM/MLIR, no compiler internals). Supports:
//   nirqoba-dep-check verify-contract <contract-file> [--json]
//                     [--params <n>] [--variadic] [--cc <name>]
//   nirqoba-dep-check verify-dep <meta-file> [--json] [--id <id>]
//                     [--version <v>] [--sha256 <hex>] [--size <bytes>]
//                     [--strict] [--min-level <level>]
//   nirqoba-dep-check invalidate --prev <meta-file>... --curr <meta-file>...
//                     [--json]
//   nirqoba-dep-check hash <file>
//
// Exit codes:
//   0 — valid / verified
//   1 — CLI / IO error
//   2 — contract or ownership violation / ABI mismatch
//   3 — insufficient evidence / stale version / transitive changed
//   4 — malformed / integrity mismatch
//   5 — prohibited or trust-escalation attempt
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "nirqoba/NVE/DependencyMetadata.h"
#include "nirqoba/NVE/FfiContract.h"
#include "nirqoba/NVE/FfiTrust.h"
#include "nirqoba/NVE/ProofCrypto.h"

namespace {

using namespace nirq::nve::ffi;

bool read_file(const std::string& path, std::string& out) {
  std::ifstream in(path, std::ios::binary);
  if (!in.is_open()) return false;
  std::ostringstream ss;
  ss << in.rdbuf();
  out = ss.str();
  return true;
}

std::string json_escape(std::string_view s) {
  std::string out;
  out.reserve(s.size() + 4);
  for (char c : s) {
    if (c == '"') out += "\\\"";
    else if (c == '\\') out += "\\\\";
    else if (c == '\n') out += "\\n";
    else if (c == '\r') out += "\\r";
    else if (c == '\t') out += "\\t";
    else out.push_back(c);
  }
  return out;
}

void usage() {
  std::cerr << "Usage:\n"
            << "  nirqoba-dep-check verify-contract <file> [--json] "
               "[--params N] [--variadic] [--cc NAME]\n"
            << "  nirqoba-dep-check verify-dep <file> [--json] [--id ID] "
               "[--version V] [--sha256 HEX] [--size N] [--strict] "
               "[--min-level LEVEL]\n"
            << "  nirqoba-dep-check invalidate --prev <file>... "
               "--curr <file>... [--json]\n"
            << "  nirqoba-dep-check hash <file>\n";
}

int cmd_hash(const std::string& path) {
  std::string content;
  if (!read_file(path, content)) {
    std::cerr << "error: cannot read '" << path << "'\n";
    return 1;
  }
  std::cout << nirq::nve::proof::sha256_hex(content) << "\n";
  return 0;
}

int cmd_verify_contract(int argc, char** argv) {
  if (argc < 3) {
    usage();
    return 1;
  }
  const std::string path = argv[2];
  bool json = false;
  bool has_params = false;
  std::size_t actual_params = 0;
  bool actual_variadic = false;
  nirq::CallingConvention actual_cc = nirq::CallingConvention::Default;

  for (int i = 3; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if (arg == "--json") {
      json = true;
    } else if (arg == "--variadic") {
      actual_variadic = true;
    } else if (arg == "--params" && i + 1 < argc) {
      actual_params = static_cast<std::size_t>(std::strtoull(argv[++i], nullptr, 10));
      has_params = true;
    } else if (arg == "--cc" && i + 1 < argc) {
      if (!parse_calling_convention(argv[++i], actual_cc)) {
        std::cerr << "error: unknown calling convention\n";
        return 1;
      }
    } else {
      std::cerr << "error: unknown argument '" << arg << "'\n";
      return 1;
    }
  }

  std::string content;
  if (!read_file(path, content)) {
    std::cerr << "error: cannot read contract '" << path << "'\n";
    return 1;
  }

  FfiContract contract;
  std::string parse_err;
  if (!parse_ffi_contract(content, contract, parse_err)) {
    if (json) {
      std::cout << "{\"ok\":false,\"status\":\"malformed\",\"error\":\""
                << json_escape(parse_err) << "\"}\n";
    } else {
      std::cerr << "invalid contract: " << parse_err << "\n";
    }
    return 4;
  }

  if (!has_params) actual_params = contract.params.size();
  const auto target = AbiTargetSpec::host_default();
  const auto result = validate_ffi_contract(contract, target, actual_params,
                                            actual_variadic, actual_cc);
  if (json) {
    std::cout << "{\"ok\":" << (result.ok ? "true" : "false")
              << ",\"symbol\":\"" << json_escape(contract.symbol)
              << "\",\"complete\":"
              << (contract.is_complete() ? "true" : "false")
              << ",\"effects\":\""
              << json_escape(format_effect_mask(contract.effects))
              << "\",\"issues\":[";
    for (std::size_t i = 0; i < result.issues.size(); ++i) {
      if (i > 0) std::cout << ",";
      const auto& iss = result.issues[i];
      std::cout << "{\"kind\":\"" << contract_issue_kind_name(iss.kind)
                << "\",\"param\":" << iss.param_index << ",\"message\":\""
                << json_escape(iss.message) << "\",\"remediation\":\""
                << json_escape(iss.remediation) << "\"}";
    }
    std::cout << "]}\n";
  } else {
    if (result.ok) {
      std::cout << "contract valid: symbol=" << contract.symbol
                << " complete=" << (contract.is_complete() ? "true" : "false")
                << " effects=" << format_effect_mask(contract.effects) << "\n";
    } else {
      for (const auto& iss : result.issues) {
        std::cerr << "contract violation ["
                  << contract_issue_kind_name(iss.kind) << "]: " << iss.message
                  << "\n";
      }
    }
  }
  return result.ok ? 0 : 2;
}

int cmd_verify_dep(int argc, char** argv) {
  if (argc < 3) {
    usage();
    return 1;
  }
  const std::string path = argv[2];
  bool json = false;
  std::string expected_id;
  std::string expected_version;
  std::string expected_sha256;
  std::uint64_t expected_size = 0;
  TrustPolicy policy;

  for (int i = 3; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if (arg == "--json") {
      json = true;
    } else if (arg == "--strict") {
      policy.mode = TrustPolicyMode::Strict;
      policy.source = nirq::nve::NvePolicySource::CommandLine;
    } else if (arg == "--id" && i + 1 < argc) {
      expected_id = argv[++i];
    } else if (arg == "--version" && i + 1 < argc) {
      expected_version = argv[++i];
    } else if (arg == "--sha256" && i + 1 < argc) {
      expected_sha256 = argv[++i];
    } else if (arg == "--size" && i + 1 < argc) {
      expected_size = std::strtoull(argv[++i], nullptr, 10);
    } else if (arg == "--min-level" && i + 1 < argc) {
      std::string err;
      if (!parse_trust_min_flag(argv[++i], policy, err)) {
        std::cerr << "error: " << err << "\n";
        return 1;
      }
    } else {
      std::cerr << "error: unknown argument '" << arg << "'\n";
      return 1;
    }
  }

  std::string content;
  if (!read_file(path, content)) {
    std::cerr << "error: cannot read metadata '" << path << "'\n";
    return 1;
  }

  DependencyMetadata meta;
  std::string parse_err;
  if (!parse_dependency_metadata(content, meta, parse_err)) {
    if (json) {
      std::cout << "{\"valid\":false,\"status\":\"malformed\",\"error\":\""
                << json_escape(parse_err) << "\"}\n";
    } else {
      std::cerr << "invalid metadata: " << parse_err << "\n";
    }
    return 4;
  }

  if (expected_id.empty()) expected_id = meta.dependency_id;
  if (expected_version.empty()) expected_version = meta.version;

  const auto target = AbiTargetSpec::host_default();
  const auto res = verify_dependency_metadata(meta, target, expected_id,
                                              expected_version, expected_sha256,
                                              expected_size, policy);
  if (json) {
    std::cout << "{\"valid\":" << (res.valid ? "true" : "false")
              << ",\"status\":\"" << dependency_status_name(res.status)
              << "\",\"dependency_id\":\"" << json_escape(meta.dependency_id)
              << "\",\"effective_trust\":\""
              << trust_level_name(res.effective_trust_level)
              << "\",\"is_independent_verification\":"
              << (trust_level_is_independent_verification(
                      res.effective_trust_level)
                      ? "true"
                      : "false")
              << ",\"reasons\":[";
    for (std::size_t i = 0; i < res.reasons.size(); ++i) {
      if (i > 0) std::cout << ",";
      std::cout << "\"" << json_escape(res.reasons[i]) << "\"";
    }
    std::cout << "]}\n";
  } else {
    if (res.valid) {
      std::cout << "dependency valid: id=" << meta.dependency_id
                << " version=" << meta.version
                << " trust=" << trust_level_name(res.effective_trust_level)
                << "\n";
    } else {
      std::cerr << "dependency rejected [" << dependency_status_name(res.status)
                << "]: ";
      for (const auto& r : res.reasons) std::cerr << r << " ";
      std::cerr << "\n";
    }
  }

  if (res.valid) return 0;
  switch (res.status) {
    case DependencyStatus::Malformed:
    case DependencyStatus::IntegrityMismatch:
      return 4;
    case DependencyStatus::AbiMismatch:
      return 2;
    case DependencyStatus::Prohibited:
    case DependencyStatus::EscalationAttempt:
      return 5;
    default:
      return 3;
  }
}

int cmd_invalidate(int argc, char** argv) {
  std::vector<std::string> prev_files;
  std::vector<std::string> curr_files;
  bool json = false;
  int mode = 0;  // 1 = prev, 2 = curr

  for (int i = 2; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if (arg == "--prev") {
      mode = 1;
    } else if (arg == "--curr") {
      mode = 2;
    } else if (arg == "--json") {
      json = true;
    } else if (mode == 1) {
      prev_files.emplace_back(arg);
    } else if (mode == 2) {
      curr_files.emplace_back(arg);
    } else {
      std::cerr << "error: unknown argument '" << arg << "'\n";
      return 1;
    }
  }

  auto load_map = [](const std::vector<std::string>& files,
                     std::map<std::string, DependencyMetadata>& out) -> bool {
    for (const auto& f : files) {
      std::string content;
      if (!read_file(f, content)) {
        std::cerr << "error: cannot read '" << f << "'\n";
        return false;
      }
      DependencyMetadata m;
      std::string err;
      if (!parse_dependency_metadata(content, m, err)) {
        std::cerr << "error: invalid metadata '" << f << "': " << err << "\n";
        return false;
      }
      out[m.dependency_id] = std::move(m);
    }
    return true;
  };

  std::map<std::string, DependencyMetadata> prev_map;
  std::map<std::string, DependencyMetadata> curr_map;
  if (!load_map(prev_files, prev_map) || !load_map(curr_files, curr_map)) {
    return 4;
  }

  const auto invalidated = compute_invalidation_set(prev_map, curr_map);
  if (json) {
    std::cout << "{\"invalidated\":[";
    for (std::size_t i = 0; i < invalidated.size(); ++i) {
      if (i > 0) std::cout << ",";
      std::cout << "\"" << json_escape(invalidated[i]) << "\"";
    }
    std::cout << "]}\n";
  } else {
    for (const auto& id : invalidated) {
      std::cout << id << "\n";
    }
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    usage();
    return 1;
  }
  const std::string_view cmd = argv[1];
  if (cmd == "hash") {
    if (argc != 3) {
      usage();
      return 1;
    }
    return cmd_hash(argv[2]);
  }
  if (cmd == "verify-contract") return cmd_verify_contract(argc, argv);
  if (cmd == "verify-dep") return cmd_verify_dep(argc, argv);
  if (cmd == "invalidate") return cmd_invalidate(argc, argv);
  usage();
  return 1;
}
