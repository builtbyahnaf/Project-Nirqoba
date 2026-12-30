// Reproducible benchmark for NVE S5 structured security auditing.
// Build target: nirqoba_audit_bench (Windows x64, RelWithDebInfo).
// Run from any writable directory. The benchmark creates its own temporary
// directory and removes it before exiting.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "audit_internal.h"
#include "nirqoba/runtime/audit.h"

#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#else
#  include <unistd.h>
#endif

namespace {

using Clock = std::chrono::steady_clock;

double elapsed_ms(Clock::time_point start, Clock::time_point end) {
  return std::chrono::duration<double, std::milli>(end - start).count();
}

double median(std::vector<double> values) {
  std::sort(values.begin(), values.end());
  const std::size_t n = values.size();
  if (n == 0) return 0.0;
  if (n % 2 == 1) return values[n / 2];
  return (values[n / 2 - 1] + values[n / 2]) / 2.0;
}

// Nearest-rank sample percentile. The result is the observed sample latency at
// the requested percentile, not an interpolated estimate.
double percentile(std::vector<double> values, int percent) {
  std::sort(values.begin(), values.end());
  const std::size_t n = values.size();
  if (n == 0) return 0.0;
  if (percent <= 0) return values.front();
  if (percent >= 100) return values.back();
  const std::size_t rank =
      (static_cast<std::size_t>(percent) * n + 99u) / 100u;
  const std::size_t index = rank <= 1 ? 0 : rank - 1;
  return values[std::min(index, n - 1)];
}

struct BatchTiming {
  double median_ms = 0.0;
  double p95_ms = 0.0;
  double p99_ms = 0.0;
  double ns_per_event = 0.0;
  double events_per_second = 0.0;
};

template <typename Fn>
BatchTiming measure_batches(Fn batch, std::size_t events_per_batch, int runs) {
  std::vector<double> samples;
  samples.reserve(static_cast<std::size_t>(runs));
  for (int run = 0; run < runs; ++run) {
    const Clock::time_point start = Clock::now();
    batch();
    const Clock::time_point end = Clock::now();
    samples.push_back(elapsed_ms(start, end));
  }
  BatchTiming out;
  out.median_ms = median(samples);
  out.p95_ms = percentile(samples, 95);
  out.p99_ms = percentile(samples, 99);
  out.ns_per_event =
      events_per_batch == 0 ? 0.0
                            : (out.median_ms * 1e6) /
                                  static_cast<double>(events_per_batch);
  out.events_per_second =
      out.median_ms <= 0.0 ? 0.0 : events_per_batch / (out.median_ms / 1000.0);
  return out;
}

std::vector<uint8_t> make_key(uint8_t seed) {
  std::vector<uint8_t> key(32);
  for (std::size_t i = 0; i < key.size(); ++i) {
    key[i] = static_cast<uint8_t>((seed + i * 13) & 0xff);
  }
  return key;
}

std::uintmax_t file_size(const std::string& path) {
  std::error_code ec;
  const auto size = std::filesystem::file_size(path, ec);
  return ec ? 0 : static_cast<std::uintmax_t>(size);
}

class BenchmarkDir {
 public:
  BenchmarkDir() {
    const auto base = std::filesystem::temp_directory_path();
#ifdef _WIN32
    const unsigned long pid = GetCurrentProcessId();
#else
    const unsigned long pid = static_cast<unsigned long>(getpid());
#endif
    root_ = base / ("nrq_audit_bench_" + std::to_string(pid));
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
    std::filesystem::create_directories(root_, ec);
  }
  ~BenchmarkDir() {
    nrq_audit_shutdown();
    nrq_audit_forget_keys();
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }
  std::string file(const char* name) const {
    return (root_ / name).string();
  }

 private:
  std::filesystem::path root_;
};

struct Config {
  std::string log;
  std::string anchor;
  std::vector<uint8_t> record_key;
  std::vector<uint8_t> anchor_key;
};

bool configure(const Config& cfg, int32_t sync_mode, bool with_anchor = true) {
  return nrq_audit_configure(
             cfg.log.c_str(), cfg.record_key.data(), cfg.record_key.size(),
             with_anchor ? cfg.anchor_key.data() : nullptr,
             with_anchor ? cfg.anchor_key.size() : 0,
             with_anchor ? cfg.anchor.c_str() : nullptr, 0, 0, sync_mode, 0) ==
         NRQ_AUDIT_OK;
}

bool app_emit(std::size_t index) {
  const std::string resource = "bench-resource-" + std::to_string(index);
  return nrq_audit_emit_application(
             "app.bench", "info", "bench", "app.bench", resource.c_str(),
             "bench-corr") == NRQ_AUDIT_OK;
}

bool trusted_emit() {
  return nirq::audit::emit_trusted(
             nirq::audit::Component::Runtime, "runtime.init", "success",
             "bench", "runtime.init", nullptr, nullptr, nullptr) ==
         NRQ_AUDIT_OK;
}

}  // namespace

int main() {
  BenchmarkDir dir;
  const Config base{dir.file("base.log"), dir.file("base.anchor"),
                    make_key(1), make_key(101)};

  // 1. Overhead when auditing is not configured: fast path should be bounded
  // and observable only through the dropped_mandatory counter.
  std::size_t unconfigured_failures = 0;
  constexpr std::size_t kUnconfigured = 100000;
  const auto unconfigured = measure_batches(
      [&]() {
        for (std::size_t i = 0; i < kUnconfigured; ++i) {
          if (!trusted_emit()) ++unconfigured_failures;
        }
      },
      kUnconfigured, 20);
  NrqAuditStatus unconfigured_status{};
  nrq_audit_status(&unconfigured_status);

  // 2. Generation and persistence (sync none = buffered write, durable = flush
  // each record through the platform storage layer).
  Config none_cfg = base;
  none_cfg.log = dir.file("generation.log");
  none_cfg.anchor = dir.file("generation.anchor");
  if (!configure(none_cfg, NRQ_AUDIT_SYNC_NONE)) return 1;
  constexpr std::size_t kNonDurable = 2000;
  const auto generation = measure_batches(
      [&]() {
        for (std::size_t i = 0; i < kNonDurable; ++i) {
          if (!app_emit(i)) std::abort();
        }
      },
      kNonDurable, 20);
  nrq_audit_shutdown();

  Config durable_cfg = base;
  durable_cfg.log = dir.file("durable.log");
  durable_cfg.anchor = dir.file("durable.anchor");
  if (!configure(durable_cfg, NRQ_AUDIT_SYNC_DURABLE)) return 1;
  constexpr std::size_t kDurable = 200;
  const auto persistence = measure_batches(
      [&]() {
        for (std::size_t i = 0; i < kDurable; ++i) {
          if (!app_emit(i)) std::abort();
        }
      },
      kDurable, 10);
  nrq_audit_shutdown();
  nrq_audit_forget_keys();

  // 3. Verification throughput over a larger chain.
  Config verify_cfg = base;
  verify_cfg.log = dir.file("verify.log");
  verify_cfg.anchor = dir.file("verify.anchor");
  if (!configure(verify_cfg, NRQ_AUDIT_SYNC_NONE)) return 1;
  constexpr std::size_t kVerifyRecords = 5000;
  for (std::size_t i = 0; i < kVerifyRecords; ++i) {
    if (!app_emit(i)) return 1;
  }
  std::vector<double> verify_samples;
  uint64_t verified_records = 0;
  for (int run = 0; run < 20; ++run) {
    const Clock::time_point start = Clock::now();
    NrqAuditVerification verification{};
    const int32_t status = nrq_audit_verify(&verification);
    const Clock::time_point end = Clock::now();
    if (status != NRQ_AUDIT_OK) return 1;
    verified_records = verification.records;
    verify_samples.push_back(elapsed_ms(start, end));
  }
  const double verify_median_ms = median(verify_samples);
  const double verify_p95_ms = percentile(verify_samples, 95);
  const double verify_p99_ms = percentile(verify_samples, 99);

  // 4. Storage growth on the same non-durable chain.
  const std::uintmax_t verify_size = file_size(verify_cfg.log);

  Config growth_cfg = base;
  growth_cfg.log = dir.file("growth.log");
  growth_cfg.anchor = dir.file("growth.anchor");
  if (!configure(growth_cfg, NRQ_AUDIT_SYNC_NONE)) return 1;
  const std::uintmax_t growth_before = file_size(growth_cfg.log);
  constexpr std::size_t kGrowthRecords = 1000;
  for (std::size_t i = 0; i < kGrowthRecords; ++i) {
    if (!trusted_emit()) return 1;
  }
  const std::uintmax_t growth_after = file_size(growth_cfg.log);
  const double bytes_per_record =
      static_cast<double>(growth_after - growth_before) /
      static_cast<double>(kGrowthRecords);
  nrq_audit_shutdown();
  nrq_audit_forget_keys();

  // 5. Concurrency: serialized append path from four worker threads.
  Config concurrent_cfg = base;
  concurrent_cfg.log = dir.file("concurrent.log");
  concurrent_cfg.anchor = dir.file("concurrent.anchor");
  if (!configure(concurrent_cfg, NRQ_AUDIT_SYNC_NONE)) return 1;
  constexpr int kThreads = 4;
  constexpr std::size_t kPerThread = 500;
  std::vector<double> concurrent_samples;
  for (int run = 0; run < 20; ++run) {
    std::atomic<std::size_t> failures{0};
    const Clock::time_point start = Clock::now();
    std::vector<std::thread> workers;
    for (int t = 0; t < kThreads; ++t) {
      workers.emplace_back([&failures]() {
        for (std::size_t i = 0; i < kPerThread; ++i) {
          if (!trusted_emit()) failures.fetch_add(1);
        }
      });
    }
    for (std::thread& worker : workers) worker.join();
    const Clock::time_point end = Clock::now();
    if (failures.load() != 0) return 1;
    concurrent_samples.push_back(elapsed_ms(start, end));
  }
  const double concurrent_ms = median(concurrent_samples);
  const double concurrent_p95_ms = percentile(concurrent_samples, 95);
  const double concurrent_p99_ms = percentile(concurrent_samples, 99);
  const std::size_t concurrent_events = kThreads * kPerThread;
  const double concurrent_per_second =
      concurrent_ms <= 0.0 ? 0.0 : concurrent_events / (concurrent_ms / 1000.0);
  nrq_audit_shutdown();
  nrq_audit_forget_keys();

  // 6. Checkpoint and standalone checkpoint-export/verify cost.
  Config checkpoint_cfg = base;
  checkpoint_cfg.log = dir.file("checkpoint.log");
  checkpoint_cfg.anchor = dir.file("checkpoint.anchor");
  if (!configure(checkpoint_cfg, NRQ_AUDIT_SYNC_NONE)) return 1;
  for (std::size_t i = 0; i < 100; ++i) {
    if (!app_emit(i)) return 1;
  }
  std::vector<double> checkpoint_samples;
  for (int run = 0; run < 20; ++run) {
    const Clock::time_point start = Clock::now();
    if (nrq_audit_checkpoint() != NRQ_AUDIT_OK) return 1;
    const Clock::time_point end = Clock::now();
    checkpoint_samples.push_back(elapsed_ms(start, end));
  }
  const double checkpoint_median_ms = median(checkpoint_samples);
  const double checkpoint_p95_ms = percentile(checkpoint_samples, 95);
  const double checkpoint_p99_ms = percentile(checkpoint_samples, 99);

  std::vector<double> export_samples;
  const std::string exported = dir.file("export.json");
  for (int run = 0; run < 20; ++run) {
    const Clock::time_point start = Clock::now();
    if (nrq_audit_export_checkpoint(exported.c_str()) != NRQ_AUDIT_OK) {
      return 1;
    }
    NrqAuditCheckpointInfo info{};
    if (nrq_audit_verify_checkpoint(exported.c_str(),
                                    checkpoint_cfg.anchor_key.data(),
                                    checkpoint_cfg.anchor_key.size(),
                                    &info) != NRQ_AUDIT_OK) {
      return 1;
    }
    const Clock::time_point end = Clock::now();
    export_samples.push_back(elapsed_ms(start, end));
  }
  const double export_verify_median_ms = median(export_samples);
  const double export_verify_p95_ms = percentile(export_samples, 95);
  const double export_verify_p99_ms = percentile(export_samples, 99);
  nrq_audit_shutdown();
  nrq_audit_forget_keys();

  std::printf("{\n");
  std::printf("  \"milestone\": \"1.254-beta\",\n");
  std::printf("  \"platform\": \"Windows x64 RelWithDebInfo\",\n");
  std::printf("  \"percentiles\": \"nearest-rank over batch samples\",\n");
  std::printf("  \"unconfigured_trusted_emit\": {\"events\": %zu, "
              "\"samples\": 20, \"median_ms\": %.3f, "
              "\"p95_ms\": %.3f, \"p99_ms\": %.3f, "
              "\"ns_per_event\": %.1f, "
              "\"failures\": %zu, \"dropped_mandatory\": %llu},\n",
              kUnconfigured, unconfigured.median_ms, unconfigured.p95_ms,
              unconfigured.p99_ms, unconfigured.ns_per_event,
              unconfigured_failures,
              static_cast<unsigned long long>(
                  unconfigured_status.dropped_mandatory));
  std::printf("  \"generation_sync_none\": {\"events\": %zu, "
              "\"samples\": 20, \"median_ms\": %.3f, "
              "\"p95_ms\": %.3f, \"p99_ms\": %.3f, "
              "\"ns_per_event\": %.1f, "
              "\"events_per_second\": %.1f},\n",
              kNonDurable, generation.median_ms, generation.p95_ms,
              generation.p99_ms, generation.ns_per_event,
              generation.events_per_second);
  std::printf("  \"persistence_sync_durable\": {\"events\": %zu, "
              "\"samples\": 10, \"median_ms\": %.3f, "
              "\"p95_ms\": %.3f, \"p99_ms\": %.3f, "
              "\"ns_per_event\": %.1f, "
              "\"events_per_second\": %.1f},\n",
              kDurable, persistence.median_ms, persistence.p95_ms,
              persistence.p99_ms, persistence.ns_per_event,
              persistence.events_per_second);
  std::printf("  \"verification\": {\"records\": %llu, "
              "\"samples\": 20, \"median_ms\": %.3f, "
              "\"p95_ms\": %.3f, \"p99_ms\": %.3f, "
              "\"ns_per_record\": %.1f, "
              "\"records_per_second\": %.1f},\n",
              static_cast<unsigned long long>(verified_records),
              verify_median_ms, verify_p95_ms, verify_p99_ms,
              verified_records == 0
                  ? 0.0
                  : verify_median_ms * 1e6 / verified_records,
              verify_median_ms <= 0.0
                  ? 0.0
                  : verified_records / (verify_median_ms / 1000.0));
  std::printf("  \"storage_growth\": {\"records_emitted\": %zu, "
              "\"chain_records\": %llu, \"bytes_total\": %llu, "
              "\"bytes_before_records\": %llu, "
              "\"bytes_per_record\": %.1f},\n",
              kGrowthRecords,
              static_cast<unsigned long long>(kGrowthRecords + 1),
              static_cast<unsigned long long>(verify_size),
              static_cast<unsigned long long>(growth_before),
              bytes_per_record);
  std::printf("  \"concurrency\": {\"threads\": %d, \"events\": %zu, "
              "\"samples\": 20, \"median_ms\": %.3f, "
              "\"p95_ms\": %.3f, \"p99_ms\": %.3f, "
              "\"events_per_second\": %.1f},\n",
              kThreads, concurrent_events, concurrent_ms,
              concurrent_p95_ms, concurrent_p99_ms, concurrent_per_second);
  std::printf("  \"checkpoint\": {\"samples\": 20, "
              "\"median_ms\": %.3f, \"p95_ms\": %.3f, "
              "\"p99_ms\": %.3f},\n",
              checkpoint_median_ms, checkpoint_p95_ms, checkpoint_p99_ms);
  std::printf("  \"export_and_verify_checkpoint\": {\"samples\": 20, "
              "\"median_ms\": %.3f, \"p95_ms\": %.3f, "
              "\"p99_ms\": %.3f}\n",
              export_verify_median_ms, export_verify_p95_ms,
              export_verify_p99_ms);
  std::printf("}\n");
  return 0;
}
