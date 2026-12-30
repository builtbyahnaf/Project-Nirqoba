// S7 execution-isolation spawn overhead benchmark (Windows x64).
//
// Measures the per-launch cost added by opt-in isolated process creation:
// ordinary spawn+wait versus isolated spawn+wait (default policy, hard-limit
// policy, captured stdio) plus policy create/validate cost. The child is
// cmd.exe /d /c exit 0 so process startup dominates; the relevant result is
// the difference between ordinary and isolated cases on the same host.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include <windows.h>

#include "nirqoba/runtime/isolation.h"
#include "nirqoba/runtime/process.h"

namespace {

struct Stats {
  double min_ms;
  double p50_ms;
  double p95_ms;
  double p99_ms;
  double max_ms;
  double mean_ms;
};

Stats compute_stats(std::vector<double> samples) {
  Stats stats{};
  if (samples.empty()) return stats;
  std::sort(samples.begin(), samples.end());
  const size_t n = samples.size();
  auto pct = [&](double p) {
    size_t rank = static_cast<size_t>(std::ceil(p / 100.0 * n));
    if (rank == 0) rank = 1;
    if (rank > n) rank = n;
    return samples[rank - 1];
  };
  double sum = 0.0;
  for (double v : samples) sum += v;
  stats.min_ms = samples.front();
  stats.p50_ms = pct(50.0);
  stats.p95_ms = pct(95.0);
  stats.p99_ms = pct(99.0);
  stats.max_ms = samples.back();
  stats.mean_ms = sum / static_cast<double>(n);
  return stats;
}

std::string child_program() {
  wchar_t module[MAX_PATH + 1];
  const DWORD length = GetModuleFileNameW(nullptr, module, MAX_PATH);
  std::wstring path(module, length);
  const size_t slash = path.find_last_of(L"\\/");
  if (slash != std::wstring::npos) {
    path = path.substr(0, slash + 1) + L"nirqoba_isolation_bench_child.exe";
  }
  const int needed = WideCharToMultiByte(CP_UTF8, 0, path.c_str(),
                                         static_cast<int>(path.size()), nullptr,
                                         0, nullptr, nullptr);
  std::string out(static_cast<size_t>(needed), '\0');
  WideCharToMultiByte(CP_UTF8, 0, path.c_str(), static_cast<int>(path.size()),
                      out.data(), needed, nullptr, nullptr);
  return out;
}

bool create_command(void** command, const std::string& program, bool capture,
                    std::string& error) {
  if (nrq_process_command_create(program.c_str(), command) != 0) {
    error = "command create failed";
    return false;
  }
  for (int32_t stream = 0; stream < 3; ++stream) {
    const int32_t mode = (capture && stream != 0) ? 1 : 2;
    if (nrq_process_command_set_stdio(*command, stream, mode) != 0) {
      nrq_process_command_free(*command);
      *command = nullptr;
      error = "stdio setup failed";
      return false;
    }
  }
  return true;
}

bool create_policy(void** policy, bool limits, std::string& error) {
  if (nrq_isolation_policy_create(policy) != 0) {
    error = "policy create failed";
    return false;
  }
  if (limits) {
    if (nrq_isolation_policy_set_limits(*policy, 5000, 128ull * 1024ull * 1024ull,
                                        1000, 2, 4096) != 0) {
      nrq_isolation_policy_free(*policy);
      *policy = nullptr;
      error = "policy limits failed";
      return false;
    }
  }
  return true;
}

struct CaseResult {
  const char* name;
  Stats stats;
};

bool run_case(const char* name, const std::string& program, bool isolated,
              bool limits, bool capture, int warmup, int iterations,
              CaseResult& result, std::string& error) {
  void* command = nullptr;
  if (!create_command(&command, program, capture, error)) return false;
  void* policy = nullptr;
  if (isolated && !create_policy(&policy, limits, error)) {
    nrq_process_command_free(command);
    return false;
  }
  auto one = [&]() -> bool {
    void* process = nullptr;
    const int32_t status = isolated
                               ? nrq_process_spawn_isolated(command, policy,
                                                            &process)
                               : nrq_process_spawn(command, &process);
    if (status != 0 || process == nullptr) {
      error = "spawn failed";
      return false;
    }
    const int32_t waited = nrq_process_wait(process);
    nrq_process_free(process);
    if (waited != 0) {
      error = "wait failed";
      return false;
    }
    return true;
  };
  for (int i = 0; i < warmup; ++i) {
    if (!one()) {
      nrq_process_command_free(command);
      if (policy != nullptr) nrq_isolation_policy_free(policy);
      return false;
    }
  }
  std::vector<double> samples;
  samples.reserve(static_cast<size_t>(iterations));
  for (int i = 0; i < iterations; ++i) {
    const auto start = std::chrono::steady_clock::now();
    if (!one()) {
      nrq_process_command_free(command);
      if (policy != nullptr) nrq_isolation_policy_free(policy);
      return false;
    }
    const auto elapsed = std::chrono::steady_clock::now() - start;
    samples.push_back(
        std::chrono::duration<double, std::milli>(elapsed).count());
  }
  nrq_process_command_free(command);
  if (policy != nullptr) nrq_isolation_policy_free(policy);
  result.name = name;
  result.stats = compute_stats(samples);
  return true;
}

void print_stats(const char* name, const Stats& s, bool comma) {
  std::printf(
      "  \"%s\": {\"min_ms\": %.4f, \"p50_ms\": %.4f, "
      "\"p95_ms\": %.4f, \"p99_ms\": %.4f, \"max_ms\": %.4f, "
      "\"mean_ms\": %.4f}%s\n",
      name, s.min_ms, s.p50_ms, s.p95_ms, s.p99_ms, s.max_ms, s.mean_ms,
      comma ? "," : "");
}

}  // namespace

int main() {
  std::string error;
  const std::string program = child_program();
  CaseResult ordinary{"ordinary_null", {}};
  CaseResult isolated{"isolated_default_null", {}};
  CaseResult limited{"isolated_limits_null", {}};
  CaseResult capture{"isolated_default_capture", {}};
  if (!run_case("ordinary_null", program, false, false, false, 20, 120,
                ordinary, error) ||
      !run_case("isolated_default_null", program, true, false, false, 20, 120,
                isolated, error) ||
      !run_case("isolated_limits_null", program, true, true, false, 20, 120,
                limited, error) ||
      !run_case("isolated_default_capture", program, true, false, true, 10, 80,
                capture, error)) {
    std::fprintf(stderr, "benchmark failed: %s\n", error.c_str());
    return 1;
  }

  // Policy create+validate microbenchmark.
  const int policy_iterations = 2000;
  const auto pstart = std::chrono::steady_clock::now();
  for (int i = 0; i < policy_iterations; ++i) {
    void* policy = nullptr;
    if (nrq_isolation_policy_create(&policy) != 0) {
      std::fprintf(stderr, "policy create failed\n");
      return 1;
    }
    if (nrq_isolation_policy_validate(policy) != 0) {
      nrq_isolation_policy_free(policy);
      std::fprintf(stderr, "policy validate failed\n");
      return 1;
    }
    nrq_isolation_policy_free(policy);
  }
  const auto policy_elapsed =
      std::chrono::duration<double, std::milli>(
          std::chrono::steady_clock::now() - pstart)
          .count();
  const double policy_mean_ms = policy_elapsed / policy_iterations;

  std::printf("{\n");
  std::printf("  \"benchmark\": \"isolation_runtime_s7\",\n");
  std::printf("  \"platform\": \"windows-x86_64\",\n");
  std::printf("  \"timestamp\": \"2026-12-31\",\n");
  std::printf("  \"iterations\": {\"ordinary_null\": 120, "
              "\"isolated_default_null\": 120, \"isolated_limits_null\": 120, "
              "\"isolated_default_capture\": 80, \"policy_create_validate\": "
              "%d},\n",
              policy_iterations);
  std::printf("  \"cases\": {\n");
  print_stats(ordinary.name, ordinary.stats, true);
  print_stats(isolated.name, isolated.stats, true);
  print_stats(limited.name, limited.stats, true);
  print_stats(capture.name, capture.stats, true);
  std::printf("    \"policy_create_validate_mean_ms\": %.6f\n",
              policy_mean_ms);
  std::printf("  }\n}\n");
  return 0;
}
