// NVE Phase 9 proof-system benchmark harness (untrusted tooling, not TCB).
//
// Measures deterministic certificate serialization/parsing/verification,
// malformed-input bounds, dependency-graph operations, and proof-cache
// overhead for the standalone `nirqoba_proof_kernel` library.

#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#endif

#include "nirqoba/NVE/ProofCache.h"
#include "nirqoba/NVE/ProofChecker.h"
#include "nirqoba/NVE/ProofCrypto.h"
#include "nirqoba/NVE/ProofIR.h"
#include "nirqoba/NVE/ProofSerializer.h"

namespace {

using namespace nirq::nve::proof;
using Clock = std::chrono::steady_clock;

template <typename Fn>
double average_microseconds(std::size_t iterations, Fn&& fn) {
    const auto start = Clock::now();
    for (std::size_t i = 0; i < iterations; ++i) {
        fn();
    }
    const auto end = Clock::now();
    const double total_us =
        std::chrono::duration<double, std::micro>(end - start).count();
    return total_us / static_cast<double>(iterations);
}

ProofObligation make_bench_obligation() {
    ProofObligation ob;
    ob.obligation_id = "obl-bench-true";
    ob.proposition = Proposition::make_bool(true);
    ob.source_file = "bench.nveproof";
    ob.source_line = 1;
    ob.source_column = 1;
    ob.origin_kind = "manual";
    ob.spec_sha256 = ob.proposition.sha256();
    return ob;
}

ProofCertificate make_true_certificate(const ProofObligation& ob, std::size_t steps) {
    ProofCertificate cert;
    cert.format_version = "NVE-PROOF-V1";
    cert.obligation_id = ob.obligation_id;
    cert.generator_kind = "benchmark-untrusted";
    cert.steps.reserve(steps);
    for (std::size_t i = 1; i <= steps; ++i) {
        ProofStep step;
        step.step_id = static_cast<std::uint64_t>(i);
        step.rule = ProofRule::TrueIntro;
        step.conclusion = Proposition::make_bool(true);
        cert.steps.push_back(std::move(step));
    }
    cert.conclusion_step_id = static_cast<std::uint64_t>(steps);
    return cert;
}

void print_peak_memory() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX counters{};
    if (GetProcessMemoryInfo(
            GetCurrentProcess(),
            reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
            sizeof(counters))) {
        const double peak_mb =
            static_cast<double>(counters.PeakWorkingSetSize) / (1024.0 * 1024.0);
        std::cout << "peak_working_set_mb=" << std::fixed << std::setprecision(2)
                  << peak_mb << "\n";
        return;
    }
#endif
    std::cout << "peak_working_set_mb=unavailable\n";
}

bool run_certificate_benchmarks() {
    const ProofObligation ob = make_bench_obligation();
    ProofChecker checker;
    CheckerLimits limits;
    std::cout << "certificate_benchmarks\n";
    std::cout << "steps,bytes,serialize_us,parse_us,verify_us,status\n";

    const std::size_t sizes[] = {1, 16, 64, 256, 1024, 4096};
    bool ok = true;
    for (std::size_t steps : sizes) {
        const ProofCertificate cert = make_true_certificate(ob, steps);
        const std::size_t iterations = steps <= 256 ? 50 : (steps <= 1024 ? 10 : 5);

        const std::string serialized = serialize_certificate(cert);
        const double serialize_us = average_microseconds(iterations, [&] {
            const std::string again = serialize_certificate(cert);
            if (again.size() != serialized.size()) {
                ok = false;
            }
        });

        ProofCertificate parsed;
        std::string error;
        const ProofStatus parse_once =
            deserialize_certificate(serialized, parsed, limits, error);
        if (parse_once != ProofStatus::Proven) {
            std::cout << steps << "," << serialized.size() << ",parse_failed,"
                      << error << ",,\n";
            ok = false;
            continue;
        }
        const double parse_us = average_microseconds(iterations, [&] {
            ProofCertificate scratch;
            const ProofStatus status =
                deserialize_certificate(serialized, scratch, limits, error);
            if (status != ProofStatus::Proven) {
                ok = false;
            }
        });

        const ProofStatus verify_once = checker.verify(ob, parsed, {}, limits).status;
        if (verify_once != ProofStatus::Proven) {
            ok = false;
        }
        const double verify_us = average_microseconds(iterations, [&] {
            if (checker.verify(ob, parsed, {}, limits).status != ProofStatus::Proven) {
                ok = false;
            }
        });

        std::cout << steps << "," << serialized.size() << "," << std::fixed
                  << std::setprecision(1) << serialize_us << "," << parse_us << ","
                  << verify_us << "," << proof_status_name(verify_once) << "\n";
    }
    return ok;
}

bool run_malformed_benchmarks() {
    std::cout << "malformed_benchmarks\n";
    std::cout << "case,bytes,elapsed_us,status\n";
    CheckerLimits limits;
    std::string error;
    bool ok = true;

    // Oversized input: rejected before parsing.
    std::string oversized(limits.max_cert_bytes + 1, 'x');
    double elapsed_us = average_microseconds(5, [&] {
        ProofObligation ob;
        ProofCertificate cert;
        if (deserialize_bundle(oversized, ob, cert, limits, error) !=
            ProofStatus::ResourceLimit) {
            ok = false;
        }
    });
    std::cout << "oversized_1MiB+1," << oversized.size() << "," << std::fixed
              << std::setprecision(1) << elapsed_us << ",ResourceLimit\n";

    // Pathologically deep proposition: rejected at the depth bound without
    // recursive descent or stack overflow.
    constexpr std::size_t kDepth = 4096;
    std::string deep = "(BoolConst true)";
    for (std::size_t i = 0; i < kDepth; ++i) {
        deep = "(Not " + deep + ")";
    }
    Proposition parsed_prop;
    bool deep_rejected = false;
    elapsed_us = average_microseconds(5, [&] {
        error.clear();
        deep_rejected = !deserialize_proposition(deep, parsed_prop, 64, error);
        if (!deep_rejected || error.find("depth") == std::string::npos) {
            ok = false;
        }
    });
    std::cout << "deep_proposition_depth_4096," << deep.size() << "," << std::fixed
              << std::setprecision(1) << elapsed_us << ","
              << (deep_rejected ? "ResourceLimit(rejected)" : "UNEXPECTED") << "\n";

    // Non-canonical percent-encoding is rejected fail-closed.
    Proposition bad_prop;
    bool bad_rejected = false;
    elapsed_us = average_microseconds(100, [&] {
        error.clear();
        bad_rejected = !deserialize_proposition("(Var a%2Db)", bad_prop, 64, error);
        if (!bad_rejected) {
            ok = false;
        }
    });
    std::cout << "noncanonical_percent_escape,10," << std::fixed
              << std::setprecision(1) << elapsed_us << ","
              << (bad_rejected ? "InvalidCertificate(rejected)" : "UNEXPECTED")
              << "\n";
    return ok;
}

bool run_dependency_cache_benchmarks() {
    std::cout << "dependency_cache_benchmarks\n";
    std::cout << "case,nodes,elapsed_us,result\n";
    bool ok = true;
    constexpr std::size_t kNodes = 1000;

    DependencyGraph graph;
    for (std::size_t i = 0; i < kNodes; ++i) {
        const std::string id = "node-" + std::to_string(i);
        std::vector<std::string> deps;
        if (i > 0) {
            deps.push_back("node-" + std::to_string(i - 1));
        }
        graph.upsert({id, sha256_hex("fp:" + id), std::move(deps)});
    }

    std::string fingerprint;
    const double fingerprint_us = average_microseconds(5, [&] {
        fingerprint = graph.dependency_fingerprint("node-" + std::to_string(kNodes - 1));
        if (fingerprint.size() != 64) {
            ok = false;
        }
    });
    std::cout << "dependency_fingerprint_chain," << kNodes << "," << std::fixed
              << std::setprecision(1) << fingerprint_us << ",ok\n";

    const double dependents_us = average_microseconds(5, [&] {
        const auto dependents = graph.transitive_dependents("node-0");
        if (dependents.size() != kNodes - 1) {
            ok = false;
        }
    });
    std::cout << "transitive_dependents_chain," << kNodes << "," << std::fixed
              << std::setprecision(1) << dependents_us << "," << (kNodes - 1) << "\n";

    std::vector<std::string> cycle;
    const double cycle_us = average_microseconds(5, [&] {
        if (graph.has_cycle(cycle)) {
            ok = false;
        }
    });
    std::cout << "has_cycle_acyclic_chain," << kNodes << "," << std::fixed
              << std::setprecision(1) << cycle_us << ",false\n";

    ProofCache cache;
    std::vector<ProofCacheKey> keys;
    keys.reserve(kNodes);
    for (std::size_t i = 0; i < kNodes; ++i) {
        const std::string id = "node-" + std::to_string(i);
        keys.push_back(ProofCacheKey{id, sha256_hex("prop:" + id),
                                     sha256_hex("cert:" + id),
                                     sha256_hex("dep:" + id)});
    }
    const double store_us = average_microseconds(5, [&] {
        cache.clear();
        for (const ProofCacheKey& key : keys) {
            cache.store(key, ProofStatus::Proven, ProofChecker::kCheckerId);
        }
        if (cache.size() != kNodes) {
            ok = false;
        }
    });
    std::cout << "cache_store_entries," << kNodes << "," << std::fixed
              << std::setprecision(1) << store_us << ",ok\n";

    const double lookup_us = average_microseconds(20, [&] {
        ProofStatus status = ProofStatus::Unproven;
        for (const ProofCacheKey& key : keys) {
            if (!cache.lookup(key, status) || status != ProofStatus::Proven) {
                ok = false;
            }
        }
    });
    std::cout << "cache_lookup_entries," << kNodes << "," << std::fixed
              << std::setprecision(1) << lookup_us / static_cast<double>(kNodes)
              << ",per_entry_us\n";

    // Measure pure selective invalidation: repopulate the cache outside the
    // timed region so store cost is not attributed to invalidation.
    double invalidate_total_us = 0.0;
    constexpr std::size_t kInvalidateIterations = 10;
    for (std::size_t iteration = 0; iteration < kInvalidateIterations; ++iteration) {
        cache.clear();
        for (const ProofCacheKey& key : keys) {
            cache.store(key, ProofStatus::Proven, ProofChecker::kCheckerId);
        }
        const auto start = Clock::now();
        const std::size_t removed =
            cache.invalidate_with_dependents(graph, "node-0");
        const auto end = Clock::now();
        invalidate_total_us +=
            std::chrono::duration<double, std::micro>(end - start).count();
        if (removed != kNodes || cache.size() != 0) {
            ok = false;
        }
    }
    const double invalidate_us =
        invalidate_total_us / static_cast<double>(kInvalidateIterations);
    std::cout << "cache_invalidate_chain," << kNodes << "," << std::fixed
              << std::setprecision(1) << invalidate_us << "," << kNodes
              << "_removed\n";
    return ok;
}

}  // namespace

int main() {
    bool ok = true;
    ok = run_certificate_benchmarks() && ok;
    ok = run_malformed_benchmarks() && ok;
    ok = run_dependency_cache_benchmarks() && ok;
    print_peak_memory();
    std::cout << "benchmark_status=" << (ok ? "ok" : "FAILED") << "\n";
    return ok ? 0 : 1;
}
