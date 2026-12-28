// runtime/include/nirqoba/runtime/nve.h
// Compiler-integrated NVE runtime enforcement ABI (Nirqoba 1.185-beta).
//
// The runtime owns an immutable process policy snapshot read once from the
// environment on the first NVE call. Every check fails closed: missing policy
// lists deny named capabilities/policies/trust boundaries, and malformed
// resource limits make every guard fail with category `enforcement_error`.
//
// Configuration variables (names are fixed; values are read once and ignored if
// changed later in the process):
//   NIRQOBA_NVE_CAPABILITIES       comma-separated allowed capability names
//   NIRQOBA_NVE_POLICIES           comma-separated enabled policy names
//   NIRQOBA_NVE_TRUST_BOUNDARIES   comma-separated crossed trust boundaries
//   NIRQOBA_NVE_PROVENANCE         comma-separated accepted provenance labels
//   NIRQOBA_NVE_MAX_GUARDS         non-negative integer guard budget
//   NIRQOBA_NVE_DEADLINE_MS        non-negative integer deadline in milliseconds
//   NIRQOBA_NVE_MAX_ALLOC_BYTES    non-negative integer allocation byte budget
//   NIRQOBA_NVE_MAX_EXEC_OPS       non-negative integer execution op budget
//   NIRQOBA_NVE_MAX_RECURSION_DEPTH non-negative integer recursion depth limit
//
// The deadline clock starts at the first NVE call in the process. Missing
// variables mean "no limit configured" for the resource variables and
// "empty allow-list" for the four named policy variables.
#pragma once

#include <cstdint>

extern "C" {

// Checks one compiled runtime/hybrid clause. `passed` is non-zero when the
// clause holds. `metadata` carries the clause kind, condition text, source
// location, function and control-flow context; `predicate_category` is the
// manifest failure category used when the predicate fails. On any failure this
// writes one deterministic NRQ3061 diagnostic to stderr and terminates the
// process with exit code 70; it does not return. Config, guard-budget and
// deadline failures are reported before predicate failure and override the
// category with `enforcement_error` or `resource_limit`.
void nrq_nve_guard(std::int32_t passed, const char* metadata,
                   const char* obligation_id, const char* predicate_category);

// Checks one explicitly declared runtime NVE rejection clause. `allowed` is
// non-zero when the rejected condition is false. When it is zero this emits
// exactly `NRQ_NVE: Operation rejected.` on standard error (falling back to
// the platform debug channel when no standard error handle is available),
// returns zero, and does not terminate the process; the caller must branch to
// its safe rejection path (typically returning a zero value) instead of
// continuing the rejected operation. On the allowed path it returns non-zero
// unchanged. No condition text, source location, policy, operand, stack or
// other metadata is ever emitted, and nothing is emitted twice. This entry
// point is used only for `reject` clauses; `require`/`assert` clauses keep
// the fail-closed `nrq_nve_guard` behavior above.
std::int32_t nrq_nve_reject_guard(std::int32_t allowed);

// Named allow-list checks. Return 1 when allowed, 0 otherwise. Provenance is
// a deployment allow-list of accepted provenance labels, not runtime taint
// tracking; Phase 6 provenance remains a compile-time static analysis.
std::int32_t nrq_nve_capability(const char* name);
std::int32_t nrq_nve_policy(const char* name);
std::int32_t nrq_nve_trust_boundary(const char* name);
std::int32_t nrq_nve_provenance(const char* name);

// Resource helpers exposed to Nirqoba programs through lib/std/nve.nrqba.
// Return 1 when a configured limit still permits work, 0 when exhausted or
// invalid; with no configured limit they return 1.
std::int32_t nrq_nve_deadline_ok(void);
std::int32_t nrq_nve_guard_budget_ok(void);
// Remaining guard count or milliseconds. Return -1 when no limit is configured,
// 0 when exhausted or invalid.
std::int64_t nrq_nve_remaining_guards(void);
std::int64_t nrq_nve_remaining_ms(void);

// Phase 8.4: Resource Guarantees runtime API.
//
// Allocation budget helpers. Counters are process-global std::atomic with
// overflow-safe CAS updates. Charge returns 0 on negative, config_error,
// overflow, or budget exceeded; returns 1 on success. Release saturates at 0
// and ignores negative values.
std::int32_t nrq_nve_alloc_budget_ok(void);
std::int32_t nrq_nve_alloc_charge(std::int64_t bytes);
void nrq_nve_alloc_release(std::int64_t bytes);
std::int64_t nrq_nve_remaining_alloc_bytes(void);

// Execution operation budget helpers.
std::int32_t nrq_nve_exec_budget_ok(void);
std::int32_t nrq_nve_exec_charge(std::int64_t ops);
std::int64_t nrq_nve_remaining_exec_ops(void);

// Per-thread recursion depth tracking. When max_depth >= 0 it is enforced in
// addition to any configured NIRQOBA_NVE_MAX_RECURSION_DEPTH env limit.
std::int32_t nrq_nve_recursion_enter(std::int64_t max_depth);
void nrq_nve_recursion_leave(void);
std::int64_t nrq_nve_recursion_depth(void);

// Monotonic milliseconds elapsed since the first NVE call in the process (>= 0).
std::int64_t nrq_nve_monotonic_ms(void);
// Checks a local deadline window [start_ms, start_ms + budget_ms) against the
// monotonic clock, also respecting NIRQOBA_NVE_DEADLINE_MS when configured.
std::int32_t nrq_nve_resource_deadline_ok(std::int64_t start_ms,
                                          std::int64_t budget_ms);

// Per-thread strict ascending lock-acquisition ordering stack.
// Acquire rejects negative, duplicate, or lock_id <= top of stack (returns 0
// without pushing); pushes and returns 1 otherwise. Release removes a matching
// lock_id if present on the current thread's stack, ignoring unknown IDs.
std::int32_t nrq_nve_lock_acquire(std::int64_t lock_id);
void nrq_nve_lock_release(std::int64_t lock_id);

}  // extern "C"
