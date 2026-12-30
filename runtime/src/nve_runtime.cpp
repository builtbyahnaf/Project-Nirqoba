// runtime/src/nve_runtime.cpp
// Portable NVE runtime enforcement state, policy snapshot and guard ABI.
//
// Design:
//   - Configuration is read once from the process environment under
//     std::call_once and then treated as immutable. Later environment mutation
//     cannot loosen or bypass an active policy.
//   - Named policy lists are exact comma-separated matches. Missing variables
//     produce empty allow-lists, so named checks deny by default.
//   - Malformed resource limits latch a configuration error; guards then fail
//     closed with category `enforcement_error` even when the predicate is true.
//   - The guard counter is std::atomic, so concurrent guards cannot lose
//     increments. Runtime policy state is synchronized, never a check-use race.
//   - Clause-point guards are not operation-form atomic transactions: a
//     condition on program memory remains a predicate evaluated at its clause
//     point. Operation-form rejection remains rejected by the compiler.
//   - Failure uses nrq_runtime_fatal (exit 70), so no user cleanup runs. This is
//     deterministic process termination; resources are reclaimed by the OS.

#include "nirqoba/runtime/nve.h"

#include <atomic>
#include <chrono>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <mutex>
#include <string>
#include <vector>

#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#else
#  include <unistd.h>
#endif

#include "audit_internal.h"
#include "nirqoba/runtime/fatal.h"

namespace {

struct NveConfig {
    bool config_error = false;
    bool has_max_guards = false;
    std::uint64_t max_guards = 0;
    bool has_deadline = false;
    std::uint64_t deadline_ms = 0;
    bool has_max_alloc_bytes = false;
    std::uint64_t max_alloc_bytes = 0;
    bool has_max_exec_ops = false;
    std::uint64_t max_exec_ops = 0;
    bool has_max_recursion_depth = false;
    std::uint64_t max_recursion_depth = 0;
    std::vector<std::string> capabilities;
    std::vector<std::string> policies;
    std::vector<std::string> trust_boundaries;
    std::vector<std::string> provenance;
    std::chrono::steady_clock::time_point start;
};

std::once_flag config_once;
NveConfig config;
std::atomic<std::uint64_t> guard_count{0};
std::atomic<std::uint64_t> alloc_bytes_used{0};
std::atomic<std::uint64_t> exec_ops_used{0};
thread_local std::uint64_t tls_recursion_depth = 0;
thread_local std::vector<std::int64_t> tls_lock_stack;

std::string trim(const std::string& text) {
    std::size_t first = 0;
    while (first < text.size() && (text[first] == ' ' || text[first] == '\t' ||
                                   text[first] == '\r' || text[first] == '\n')) {
        ++first;
    }
    std::size_t last = text.size();
    while (last > first && (text[last - 1] == ' ' || text[last - 1] == '\t' ||
                            text[last - 1] == '\r' || text[last - 1] == '\n')) {
        --last;
    }
    return text.substr(first, last - first);
}

std::vector<std::string> parse_list(const char* raw) {
    std::vector<std::string> entries;
    if (raw == nullptr) return entries;
    std::string text(raw);
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t comma = text.find(',', start);
        const std::string piece = trim(text.substr(
            start, comma == std::string::npos ? std::string::npos : comma - start));
        if (!piece.empty()) entries.push_back(piece);
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    return entries;
}

bool parse_u64(const char* raw, std::uint64_t& value) {
    if (raw == nullptr || raw[0] == '\0') return false;
    for (const char* cursor = raw; *cursor != '\0'; ++cursor) {
        if (*cursor < '0' || *cursor > '9') return false;
    }
    errno = 0;
    char* end = nullptr;
    const unsigned long long parsed = std::strtoull(raw, &end, 10);
    if (errno == ERANGE || end == raw || *end != '\0') return false;
    value = static_cast<std::uint64_t>(parsed);
    return true;
}

bool list_contains(const std::vector<std::string>& entries, const char* name) {
    if (name == nullptr) return false;
    const std::string wanted(name);
    if (wanted.empty()) return false;
    for (const std::string& entry : entries) {
        if (entry == wanted) return true;
    }
    return false;
}

void load_config() {
    config.start = std::chrono::steady_clock::now();
    config.capabilities = parse_list(std::getenv("NIRQOBA_NVE_CAPABILITIES"));
    config.policies = parse_list(std::getenv("NIRQOBA_NVE_POLICIES"));
    config.trust_boundaries =
        parse_list(std::getenv("NIRQOBA_NVE_TRUST_BOUNDARIES"));
    config.provenance = parse_list(std::getenv("NIRQOBA_NVE_PROVENANCE"));

    if (const char* raw = std::getenv("NIRQOBA_NVE_MAX_GUARDS")) {
        std::uint64_t parsed = 0;
        if (!parse_u64(raw, parsed)) {
            config.config_error = true;
        } else {
            config.has_max_guards = true;
            config.max_guards = parsed;
        }
    }
    if (const char* raw = std::getenv("NIRQOBA_NVE_DEADLINE_MS")) {
        std::uint64_t parsed = 0;
        if (!parse_u64(raw, parsed)) {
            config.config_error = true;
        } else {
            config.has_deadline = true;
            config.deadline_ms = parsed;
        }
    }
    if (const char* raw = std::getenv("NIRQOBA_NVE_MAX_ALLOC_BYTES")) {
        std::uint64_t parsed = 0;
        if (!parse_u64(raw, parsed)) {
            config.config_error = true;
        } else {
            config.has_max_alloc_bytes = true;
            config.max_alloc_bytes = parsed;
        }
    }
    if (const char* raw = std::getenv("NIRQOBA_NVE_MAX_EXEC_OPS")) {
        std::uint64_t parsed = 0;
        if (!parse_u64(raw, parsed)) {
            config.config_error = true;
        } else {
            config.has_max_exec_ops = true;
            config.max_exec_ops = parsed;
        }
    }
    if (const char* raw = std::getenv("NIRQOBA_NVE_MAX_RECURSION_DEPTH")) {
        std::uint64_t parsed = 0;
        if (!parse_u64(raw, parsed)) {
            config.config_error = true;
        } else {
            config.has_max_recursion_depth = true;
            config.max_recursion_depth = parsed;
        }
    }
}

const NveConfig& active_config() {
    std::call_once(config_once, load_config);
    return config;
}

std::uint64_t elapsed_ms(const NveConfig& current) {
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - current.start)
                             .count();
    return elapsed < 0 ? 0 : static_cast<std::uint64_t>(elapsed);
}

std::int64_t clamp_i64(std::uint64_t value) {
    return value > 0x7fffffffffffffffULL ? 0x7fffffffffffffffLL
                                         : static_cast<std::int64_t>(value);
}

std::int64_t remaining_i64(std::uint64_t used, std::uint64_t limit) {
    if (used >= limit) return 0;
    return clamp_i64(limit - used);
}

std::int32_t atomic_charge(std::atomic<std::uint64_t>& counter, bool has_limit,
                           std::uint64_t limit, std::int64_t amount) {
    if (amount < 0) return 0;
    const std::uint64_t delta = static_cast<std::uint64_t>(amount);
    std::uint64_t current_value = counter.load(std::memory_order_relaxed);
    for (;;) {
        if (current_value > std::numeric_limits<std::uint64_t>::max() - delta) {
            return 0;
        }
        const std::uint64_t next_value = current_value + delta;
        if (has_limit && next_value > limit) {
            return 0;
        }
        if (counter.compare_exchange_weak(current_value, next_value,
                                          std::memory_order_acq_rel,
                                          std::memory_order_relaxed)) {
            return 1;
        }
    }
}

void atomic_release(std::atomic<std::uint64_t>& counter, std::int64_t amount) {
    if (amount <= 0) return;
    const std::uint64_t delta = static_cast<std::uint64_t>(amount);
    std::uint64_t current_value = counter.load(std::memory_order_relaxed);
    for (;;) {
        const std::uint64_t next_value =
            (delta >= current_value) ? 0 : (current_value - delta);
        if (counter.compare_exchange_weak(current_value, next_value,
                                          std::memory_order_acq_rel,
                                          std::memory_order_relaxed)) {
            return;
        }
    }
}

// The fixed runtime rejection event. The entire message is exactly this one
// sentence and newline: no operation name, source location, policy, condition,
// operand, secret, provenance, stack or diagnosis is appended. It is written
// directly to the standard error handle (the runtime's established diagnostic
// channel) without CRT stdio so it works in both runtime configurations.
// When the standard error handle is unavailable on Windows the same exact text
// goes to the debug output channel; no other fallback text exists.
void emit_rejection_event() {
    static constexpr char kMessage[] = "NRQ_NVE: Operation rejected.\n";
    constexpr std::size_t kLength = sizeof(kMessage) - 1;
#ifdef _WIN32
    bool wrote = false;
    HANDLE handle = GetStdHandle(STD_ERROR_HANDLE);
    if (handle != INVALID_HANDLE_VALUE && handle != nullptr) {
        DWORD written = 0;
        if (WriteFile(handle, kMessage, static_cast<DWORD>(kLength), &written,
                      nullptr) != 0 &&
            written == kLength) {
            FlushFileBuffers(handle);
            wrote = true;
        }
    }
    if (!wrote) OutputDebugStringA(kMessage);
#else
    std::size_t written = 0;
    while (written < kLength) {
        const ssize_t chunk = ::write(2, kMessage + written, kLength - written);
        if (chunk > 0) {
            written += static_cast<std::size_t>(chunk);
            continue;
        }
        if (chunk < 0 && errno == EINTR) continue;
        break;
    }
#endif
}

[[noreturn]] void fail_guard(const char* category, const char* obligation_id,
                             const char* metadata, const char* detail) {
    // Record the NVE enforcement outcome before process termination. This is
    // additive evidence only: the fixed diagnostics and fatal exit semantics
    // below remain authoritative and are never altered by audit delivery.
    const char* reason = "runtime_guard";
    const char* event = "runtime.nve_guard_rejected";
    if (category != nullptr && std::strcmp(category, "enforcement_error") == 0) {
        reason = "enforcement_error";
        event = "runtime.nve_enforcement_error";
    } else if (category != nullptr && std::strcmp(category, "resource_limit") == 0) {
        reason = "resource_limit";
        event = "runtime.nve_resource_limit";
    }
    (void)nirq::audit::emit_trusted(
        nirq::audit::Component::Runtime, event, "denied", reason, "nve.guard",
        obligation_id, nullptr, nullptr, 0);
    std::string message = "NVE runtime violation: code=NRQ3061 ";
    if (metadata != nullptr && metadata[0] != '\0') {
        message += metadata;
    } else {
        message += "kind=runtime condition=\"guard failed\" location=runtime";
    }
    message += " category=";
    message += (category == nullptr || category[0] == '\0')
                   ? "runtime_guard"
                   : category;
    message += " obligation=";
    message += (obligation_id == nullptr || obligation_id[0] == '\0')
                   ? "unknown"
                   : obligation_id;
    if (detail != nullptr && detail[0] != '\0') {
        message += " detail=\"";
        message += detail;
        message += "\"";
    }
    nrq_runtime_fatal(message.c_str());
}

}  // namespace

extern "C" {

void nrq_nve_guard(std::int32_t passed, const char* metadata,
                   const char* obligation_id, const char* predicate_category) {
    const NveConfig& current = active_config();
    const std::uint64_t count = guard_count.fetch_add(1) + 1;
    if (current.config_error) {
        fail_guard("enforcement_error", obligation_id, metadata,
                   "invalid NVE runtime policy configuration");
    }
    if (current.has_max_guards && count > current.max_guards) {
        fail_guard("resource_limit", obligation_id, metadata,
                   "NVE runtime guard budget exceeded");
    }
    if (current.has_deadline &&
        elapsed_ms(current) >= current.deadline_ms) {
        fail_guard("resource_limit", obligation_id, metadata,
                   "NVE runtime deadline exceeded");
    }
    if (passed == 0) {
        fail_guard(predicate_category, obligation_id, metadata, nullptr);
    }
}

std::int32_t nrq_nve_reject_guard(std::int32_t allowed) {
    if (allowed == 0) {
        (void)nirq::audit::emit_trusted(
            nirq::audit::Component::Runtime, "runtime.nve_rejection", "denied",
            "reject_guard", "nve.reject_guard", nullptr, nullptr, nullptr, 0);
        emit_rejection_event();
        return 0;
    }
    return 1;
}

std::int32_t nrq_nve_capability(const char* name) {
    const NveConfig& current = active_config();
    return list_contains(current.capabilities, name) ? 1 : 0;
}

std::int32_t nrq_nve_policy(const char* name) {
    const NveConfig& current = active_config();
    return list_contains(current.policies, name) ? 1 : 0;
}

std::int32_t nrq_nve_trust_boundary(const char* name) {
    const NveConfig& current = active_config();
    return list_contains(current.trust_boundaries, name) ? 1 : 0;
}

std::int32_t nrq_nve_provenance(const char* name) {
    const NveConfig& current = active_config();
    return list_contains(current.provenance, name) ? 1 : 0;
}

std::int32_t nrq_nve_deadline_ok(void) {
    const NveConfig& current = active_config();
    if (current.config_error) return 0;
    if (!current.has_deadline) return 1;
    return elapsed_ms(current) < current.deadline_ms ? 1 : 0;
}

std::int32_t nrq_nve_guard_budget_ok(void) {
    const NveConfig& current = active_config();
    if (current.config_error) return 0;
    if (!current.has_max_guards) return 1;
    return guard_count.load() < current.max_guards ? 1 : 0;
}

std::int64_t nrq_nve_remaining_guards(void) {
    const NveConfig& current = active_config();
    if (current.config_error) return 0;
    if (!current.has_max_guards) return -1;
    const std::uint64_t count = guard_count.load();
    if (count >= current.max_guards) return 0;
    const std::uint64_t remaining = current.max_guards - count;
    if (remaining > 0x7fffffffffffffffULL) return 0x7fffffffffffffffLL;
    return static_cast<std::int64_t>(remaining);
}

std::int64_t nrq_nve_remaining_ms(void) {
    const NveConfig& current = active_config();
    if (current.config_error) return 0;
    if (!current.has_deadline) return -1;
    const std::uint64_t elapsed = elapsed_ms(current);
    if (elapsed >= current.deadline_ms) return 0;
    const std::uint64_t remaining = current.deadline_ms - elapsed;
    if (remaining > 0x7fffffffffffffffULL) return 0x7fffffffffffffffLL;
    return static_cast<std::int64_t>(remaining);
}

std::int32_t nrq_nve_alloc_budget_ok(void) {
    const NveConfig& current = active_config();
    if (current.config_error) return 0;
    if (!current.has_max_alloc_bytes) return 1;
    return alloc_bytes_used.load(std::memory_order_acquire) <
                   current.max_alloc_bytes
               ? 1
               : 0;
}

std::int32_t nrq_nve_alloc_charge(std::int64_t bytes) {
    const NveConfig& current = active_config();
    if (current.config_error) return 0;
    return atomic_charge(alloc_bytes_used, current.has_max_alloc_bytes,
                         current.max_alloc_bytes, bytes);
}

void nrq_nve_alloc_release(std::int64_t bytes) {
    (void)active_config();
    atomic_release(alloc_bytes_used, bytes);
}

std::int64_t nrq_nve_remaining_alloc_bytes(void) {
    const NveConfig& current = active_config();
    if (current.config_error) return 0;
    if (!current.has_max_alloc_bytes) return -1;
    return remaining_i64(alloc_bytes_used.load(std::memory_order_acquire),
                         current.max_alloc_bytes);
}

std::int32_t nrq_nve_exec_budget_ok(void) {
    const NveConfig& current = active_config();
    if (current.config_error) return 0;
    if (!current.has_max_exec_ops) return 1;
    return exec_ops_used.load(std::memory_order_acquire) < current.max_exec_ops
               ? 1
               : 0;
}

std::int32_t nrq_nve_exec_charge(std::int64_t ops) {
    const NveConfig& current = active_config();
    if (current.config_error) return 0;
    return atomic_charge(exec_ops_used, current.has_max_exec_ops,
                         current.max_exec_ops, ops);
}

std::int64_t nrq_nve_remaining_exec_ops(void) {
    const NveConfig& current = active_config();
    if (current.config_error) return 0;
    if (!current.has_max_exec_ops) return -1;
    return remaining_i64(exec_ops_used.load(std::memory_order_acquire),
                         current.max_exec_ops);
}

std::int32_t nrq_nve_recursion_enter(std::int64_t max_depth) {
    const NveConfig& current = active_config();
    if (current.config_error) return 0;
    if (tls_recursion_depth == std::numeric_limits<std::uint64_t>::max()) {
        return 0;
    }
    const std::uint64_t next_depth = tls_recursion_depth + 1;
    if (max_depth >= 0 &&
        next_depth > static_cast<std::uint64_t>(max_depth)) {
        return 0;
    }
    if (current.has_max_recursion_depth &&
        next_depth > current.max_recursion_depth) {
        return 0;
    }
    tls_recursion_depth = next_depth;
    return 1;
}

void nrq_nve_recursion_leave(void) {
    if (tls_recursion_depth > 0) --tls_recursion_depth;
}

std::int64_t nrq_nve_recursion_depth(void) {
    return clamp_i64(tls_recursion_depth);
}

std::int64_t nrq_nve_monotonic_ms(void) {
    const NveConfig& current = active_config();
    return clamp_i64(elapsed_ms(current));
}

std::int32_t nrq_nve_resource_deadline_ok(std::int64_t start_ms,
                                          std::int64_t budget_ms) {
    const NveConfig& current = active_config();
    if (current.config_error) return 0;
    if (start_ms < 0 || budget_ms < 0) return 0;
    const std::uint64_t now = elapsed_ms(current);
    if (current.has_deadline && now >= current.deadline_ms) return 0;
    const std::uint64_t start_u = static_cast<std::uint64_t>(start_ms);
    const std::uint64_t budget_u = static_cast<std::uint64_t>(budget_ms);
    if (start_u > std::numeric_limits<std::uint64_t>::max() - budget_u) {
        return 0;
    }
    if (now < start_u) {
        return budget_u > 0 ? 1 : 0;
    }
    const std::uint64_t elapsed = now - start_u;
    return elapsed < budget_u ? 1 : 0;
}

std::int32_t nrq_nve_lock_acquire(std::int64_t lock_id) {
    if (lock_id < 0) return 0;
    if (!tls_lock_stack.empty() && lock_id <= tls_lock_stack.back()) {
        return 0;
    }
    tls_lock_stack.push_back(lock_id);
    return 1;
}

void nrq_nve_lock_release(std::int64_t lock_id) {
    for (std::size_t i = tls_lock_stack.size(); i > 0; --i) {
        if (tls_lock_stack[i - 1] == lock_id) {
            tls_lock_stack.erase(tls_lock_stack.begin() +
                                 static_cast<std::ptrdiff_t>(i - 1));
            return;
        }
    }
}

}  // extern "C"
