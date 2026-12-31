// S9 recovery policy tests: classification of possible recovery actions from
// execution progress, failure category, idempotency and security sensitivity.
// These tests exercise the pure policy surface only; authority gates are
// covered in the companion authority test translation unit.

#include "test_harness.h"

#include <cstdint>

#include "nirqoba/runtime/resilience.h"

namespace {

struct Plan {
  int32_t status = 999;
  int32_t action = -1;
  uint32_t flags = 0;
};

Plan make_plan(int32_t execution_state, int32_t category, int32_t idempotent,
               int32_t security_sensitive) {
  Plan plan;
  plan.status = nrq_resilience_recovery_plan(
      execution_state, category, idempotent, security_sensitive, &plan.action,
      &plan.flags);
  return plan;
}

constexpr uint32_t kAllRecoveryFlags =
    NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUTHORITY |
    NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUDIT |
    NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_BACKOFF |
    NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_NEW_TASK;

constexpr int32_t kTransientCategories[] = {
    NRQ_RESILIENCE_CATEGORY_DEADLINE, NRQ_RESILIENCE_CATEGORY_EXHAUSTED,
    NRQ_RESILIENCE_CATEGORY_ALLOCATION, NRQ_RESILIENCE_CATEGORY_IO,
    NRQ_RESILIENCE_CATEGORY_IPC, NRQ_RESILIENCE_CATEGORY_TASK,
    NRQ_RESILIENCE_CATEGORY_UNAVAILABLE};
constexpr int32_t kNonTransientCategories[] = {
    NRQ_RESILIENCE_CATEGORY_CORRUPT, NRQ_RESILIENCE_CATEGORY_PARTIAL,
    NRQ_RESILIENCE_CATEGORY_SUPERVISION};
constexpr int32_t kAllCategories[] = {
    NRQ_RESILIENCE_CATEGORY_NONE,
    NRQ_RESILIENCE_CATEGORY_CANCELLED,
    NRQ_RESILIENCE_CATEGORY_DEADLINE,
    NRQ_RESILIENCE_CATEGORY_EXHAUSTED,
    NRQ_RESILIENCE_CATEGORY_ALLOCATION,
    NRQ_RESILIENCE_CATEGORY_IO,
    NRQ_RESILIENCE_CATEGORY_IPC,
    NRQ_RESILIENCE_CATEGORY_TASK,
    NRQ_RESILIENCE_CATEGORY_UNAVAILABLE,
    NRQ_RESILIENCE_CATEGORY_CORRUPT,
    NRQ_RESILIENCE_CATEGORY_PARTIAL,
    NRQ_RESILIENCE_CATEGORY_SECURITY,
    NRQ_RESILIENCE_CATEGORY_SUPERVISION};

constexpr int32_t kExecutionStates[] = {
    NRQ_RESILIENCE_EXEC_NOT_STARTED, NRQ_RESILIENCE_EXEC_STARTED,
    NRQ_RESILIENCE_EXEC_PARTIAL, NRQ_RESILIENCE_EXEC_COMPLETED,
    NRQ_RESILIENCE_EXEC_UNKNOWN};

}  // namespace

TEST(ResilienceRecoveryTest, PlanValidationRejectsMalformedInputs) {
  int32_t action = 77;
  uint32_t flags = 0xAAu;
  ASSERT_EQ(nrq_resilience_recovery_plan(
                NRQ_RESILIENCE_EXEC_NOT_STARTED, NRQ_RESILIENCE_CATEGORY_NONE,
                0, 0, nullptr, &flags),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_resilience_recovery_plan(
                NRQ_RESILIENCE_EXEC_NOT_STARTED, NRQ_RESILIENCE_CATEGORY_NONE,
                0, 0, &action, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(action, int32_t{77});
  ASSERT_EQ(flags, uint32_t{0xAAu});

  // Out-of-range execution states, categories, and non-binary flag inputs are
  // rejected without touching caller outputs.
  ASSERT_EQ(make_plan(-1, NRQ_RESILIENCE_CATEGORY_NONE, 0, 0).status,
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(make_plan(NRQ_RESILIENCE_EXEC_UNKNOWN + 1,
                      NRQ_RESILIENCE_CATEGORY_NONE, 0, 0)
                .status,
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(make_plan(NRQ_RESILIENCE_EXEC_NOT_STARTED, -1, 0, 0).status,
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(make_plan(NRQ_RESILIENCE_EXEC_NOT_STARTED,
                      NRQ_RESILIENCE_CATEGORY_SUPERVISION + 1, 0, 0)
                .status,
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(make_plan(NRQ_RESILIENCE_EXEC_NOT_STARTED,
                      NRQ_RESILIENCE_CATEGORY_DEADLINE, -1, 0)
                .status,
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(make_plan(NRQ_RESILIENCE_EXEC_NOT_STARTED,
                      NRQ_RESILIENCE_CATEGORY_DEADLINE, 2, 0)
                .status,
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(make_plan(NRQ_RESILIENCE_EXEC_NOT_STARTED,
                      NRQ_RESILIENCE_CATEGORY_DEADLINE, 0, -1)
                .status,
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(make_plan(NRQ_RESILIENCE_EXEC_NOT_STARTED,
                      NRQ_RESILIENCE_CATEGORY_DEADLINE, 0, 2)
                .status,
            -NRQ_RESILIENCE_ERR_INVALID);

  int32_t rejected_action = 55;
  uint32_t rejected_flags = 0x55u;
  ASSERT_EQ(nrq_resilience_recovery_plan(
                NRQ_RESILIENCE_EXEC_STARTED, NRQ_RESILIENCE_CATEGORY_CORRUPT,
                2, 1, &rejected_action, &rejected_flags),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(rejected_action, int32_t{55});
  ASSERT_EQ(rejected_flags, uint32_t{0x55u});
}

TEST(ResilienceRecoveryTest, NoFailureReturnsNoActionForEveryState) {
  for (int32_t state : kExecutionStates) {
    for (int32_t idempotent = 0; idempotent <= 1; ++idempotent) {
      for (int32_t sensitive = 0; sensitive <= 1; ++sensitive) {
        const Plan plan = make_plan(state, NRQ_RESILIENCE_CATEGORY_NONE,
                                    idempotent, sensitive);
        ASSERT_EQ(plan.status, int32_t{0});
        ASSERT_EQ(plan.action, int32_t{NRQ_RESILIENCE_RECOVERY_NONE});
        ASSERT_EQ(plan.flags, uint32_t{0});
      }
    }
  }
}

TEST(ResilienceRecoveryTest, CancellationIsNeverRetriedAutomatically) {
  for (int32_t state : kExecutionStates) {
    for (int32_t idempotent = 0; idempotent <= 1; ++idempotent) {
      for (int32_t sensitive = 0; sensitive <= 1; ++sensitive) {
        const Plan plan = make_plan(state, NRQ_RESILIENCE_CATEGORY_CANCELLED,
                                    idempotent, sensitive);
        ASSERT_EQ(plan.status, int32_t{0});
        ASSERT_EQ(plan.action, int32_t{NRQ_RESILIENCE_RECOVERY_ESCALATE});
        uint32_t expected = NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUDIT;
        if (sensitive != 0) {
          expected |= NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUTHORITY;
        }
        ASSERT_EQ(plan.flags, expected);
        ASSERT_EQ(plan.flags & NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_BACKOFF,
                  uint32_t{0});
        ASSERT_EQ(plan.flags & NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_NEW_TASK,
                  uint32_t{0});
      }
    }
  }
}

TEST(ResilienceRecoveryTest, SecurityFailuresRequireAuthorityAndNeverRetry) {
  const int32_t security_cases[] = {
      NRQ_RESILIENCE_CATEGORY_SECURITY,
      NRQ_RESILIENCE_CATEGORY_DEADLINE,
      NRQ_RESILIENCE_CATEGORY_IPC,
      NRQ_RESILIENCE_CATEGORY_PARTIAL,
  };
  for (int32_t category : security_cases) {
    for (int32_t idempotent = 0; idempotent <= 1; ++idempotent) {
      // A security category is treated as sensitive even when the caller does
      // not mark it, and a caller-marked security-sensitive transient failure
      // is never downgraded to a retry.
      const int32_t sensitive_values[] = {category ==
                                                  NRQ_RESILIENCE_CATEGORY_SECURITY
                                              ? 0
                                              : 1};
      for (int32_t sensitive : sensitive_values) {
        const Plan not_started = make_plan(
            NRQ_RESILIENCE_EXEC_NOT_STARTED, category, idempotent, sensitive);
        ASSERT_EQ(not_started.status, int32_t{0});
        ASSERT_EQ(not_started.action,
                  int32_t{NRQ_RESILIENCE_RECOVERY_REAUTHORIZE});
        ASSERT_EQ(not_started.flags,
                  uint32_t{NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUTHORITY |
                           NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUDIT |
                           NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_NEW_TASK});
        ASSERT_EQ(not_started.flags &
                      NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_BACKOFF,
                  uint32_t{0});

        for (int32_t state = NRQ_RESILIENCE_EXEC_STARTED;
             state <= NRQ_RESILIENCE_EXEC_UNKNOWN; ++state) {
          const Plan escalated = make_plan(state, category, idempotent,
                                           sensitive);
          ASSERT_EQ(escalated.status, int32_t{0});
          ASSERT_EQ(escalated.action,
                    int32_t{NRQ_RESILIENCE_RECOVERY_ESCALATE});
          ASSERT_EQ(escalated.flags,
                    uint32_t{NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUTHORITY |
                             NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUDIT});
        }
      }
    }
  }
}

TEST(ResilienceRecoveryTest, TransientNotStartedFailuresAllowBoundedRetry) {
  for (int32_t category : kTransientCategories) {
    for (int32_t idempotent = 0; idempotent <= 1; ++idempotent) {
      const Plan plan = make_plan(NRQ_RESILIENCE_EXEC_NOT_STARTED, category,
                                  idempotent, 0);
      ASSERT_EQ(plan.status, int32_t{0});
      ASSERT_EQ(plan.action, int32_t{NRQ_RESILIENCE_RECOVERY_RETRY});
      uint32_t expected =
          NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUDIT |
          NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_BACKOFF |
          NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_NEW_TASK;
      if (category == NRQ_RESILIENCE_CATEGORY_IPC) {
        expected |= NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUTHORITY;
      }
      ASSERT_EQ(plan.flags, expected);
    }
  }
}

TEST(ResilienceRecoveryTest, NonTransientNotStartedFailuresEscalate) {
  for (int32_t category : kNonTransientCategories) {
    for (int32_t idempotent = 0; idempotent <= 1; ++idempotent) {
      const Plan plan = make_plan(NRQ_RESILIENCE_EXEC_NOT_STARTED, category,
                                  idempotent, 0);
      ASSERT_EQ(plan.status, int32_t{0});
      ASSERT_EQ(plan.action, int32_t{NRQ_RESILIENCE_RECOVERY_ESCALATE});
      uint32_t expected = NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUDIT;
      if (category == NRQ_RESILIENCE_CATEGORY_CORRUPT) {
        expected |= NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_NEW_TASK;
      }
      ASSERT_EQ(plan.flags, expected);
      ASSERT_EQ(plan.flags & NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_BACKOFF,
                uint32_t{0});
    }
  }
}

TEST(ResilienceRecoveryTest, SideEffectsAndUnknownExecutionNeverRetry) {
  // Idempotency is caller context for an explicit recovery decision, not an
  // automatic retry permission once execution may have started.
  for (int32_t category : kTransientCategories) {
    for (int32_t state = NRQ_RESILIENCE_EXEC_STARTED;
         state <= NRQ_RESILIENCE_EXEC_UNKNOWN; ++state) {
      for (int32_t idempotent = 0; idempotent <= 1; ++idempotent) {
        const Plan plan = make_plan(state, category, idempotent, 0);
        ASSERT_EQ(plan.status, int32_t{0});
        ASSERT_EQ(plan.action, int32_t{NRQ_RESILIENCE_RECOVERY_ESCALATE});
        uint32_t expected = NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUDIT;
        if (category == NRQ_RESILIENCE_CATEGORY_IPC) {
          expected |= NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUTHORITY;
        }
        ASSERT_EQ(plan.flags, expected);
        ASSERT_EQ(plan.flags &
                      NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_BACKOFF,
                  uint32_t{0});
      }
    }
  }
}

TEST(ResilienceRecoveryTest, EveryClassificationIsStableAndBounded) {
  for (int32_t category : kAllCategories) {
    for (int32_t state : kExecutionStates) {
      for (int32_t idempotent = 0; idempotent <= 1; ++idempotent) {
        for (int32_t sensitive = 0; sensitive <= 1; ++sensitive) {
          const Plan first =
              make_plan(state, category, idempotent, sensitive);
          const Plan second =
              make_plan(state, category, idempotent, sensitive);
          ASSERT_EQ(first.status, int32_t{0});
          ASSERT_EQ(first.action, second.action);
          ASSERT_EQ(first.flags, second.flags);
          ASSERT_TRUE(first.action >= NRQ_RESILIENCE_RECOVERY_NONE &&
                      first.action <= NRQ_RESILIENCE_RECOVERY_ESCALATE);
          ASSERT_EQ(first.flags & ~kAllRecoveryFlags, uint32_t{0});
          if (category == NRQ_RESILIENCE_CATEGORY_NONE) {
            ASSERT_EQ(first.action, int32_t{NRQ_RESILIENCE_RECOVERY_NONE});
            ASSERT_EQ(first.flags, uint32_t{0});
          } else {
            ASSERT_NE(first.flags &
                          NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUDIT,
                      uint32_t{0});
            if (first.action == NRQ_RESILIENCE_RECOVERY_RETRY) {
              ASSERT_EQ(state, int32_t{NRQ_RESILIENCE_EXEC_NOT_STARTED});
              ASSERT_EQ(sensitive, int32_t{0});
              ASSERT_NE(category, NRQ_RESILIENCE_CATEGORY_SECURITY);
            }
            if (first.action == NRQ_RESILIENCE_RECOVERY_REAUTHORIZE) {
              ASSERT_EQ(state, int32_t{NRQ_RESILIENCE_EXEC_NOT_STARTED});
              ASSERT_NE(first.flags &
                            NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUTHORITY,
                        uint32_t{0});
            }
          }
        }
      }
    }
  }
}
