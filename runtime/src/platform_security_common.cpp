// runtime/src/platform_security_common.cpp
// Shared S10 policy storage, feature classification and audit bridge.
#include "platform_security_internal.h"

#include <new>

namespace nirq::platform_security {
namespace {

constexpr uint32_t kAllFeatures =
    NRQ_PLATFORM_FEATURE_RESTRICTED_TOKEN |
    NRQ_PLATFORM_FEATURE_LOW_INTEGRITY |
    NRQ_PLATFORM_FEATURE_STRIP_SENSITIVE_ENV |
    NRQ_PLATFORM_FEATURE_CLEAR_ENV |
    NRQ_PLATFORM_FEATURE_REQUIRE_ABS_IMAGE |
    NRQ_PLATFORM_FEATURE_STRICT_HANDLE_LIST;

}  // namespace
Policy* policy_from_handle(void* handle) {
  return static_cast<Policy*>(handle);
}

const Policy* policy_from_handle(const void* handle) {
  return static_cast<const Policy*>(handle);
}

uint32_t supported_features() { return platform_supported_features(); }

uint32_t effective_features(uint32_t requested) {
  return requested & supported_features();
}

int32_t validate_policy(const Policy& policy) {
  if ((policy.enabled & ~kAllFeatures) != 0 ||
      (policy.required & ~kAllFeatures) != 0) {
    return -NRQ_PLATFORM_ERR_POLICY;
  }
  if ((policy.required & ~policy.enabled) != 0) {
    return -NRQ_PLATFORM_ERR_POLICY;
  }
  if ((policy.required & ~supported_features()) != 0) {
    return -NRQ_PLATFORM_ERR_UNSUPPORTED;
  }
  return 0;
}

uint32_t effective_for(const Policy& policy) {
  return policy.enabled & supported_features();
}

std::string describe_policy(const Policy& policy) {
  return "enabled=" + std::to_string(policy.enabled) +
         ";required=" + std::to_string(policy.required) +
         ";effective=" + std::to_string(effective_for(policy));
}

}  // namespace nirq::platform_security

extern "C" {
int32_t nrq_platform_policy_create(void** out_policy) {
  if (out_policy == nullptr) return -NRQ_PLATFORM_ERR_INVALID;
  *out_policy = nullptr;
  auto* policy = new (std::nothrow) nirq::platform_security::Policy();
  if (policy == nullptr) return -NRQ_PLATFORM_ERR_STATE;
  *out_policy = policy;
  return 0;
}

int32_t nrq_platform_policy_free(void* handle) {
  delete nirq::platform_security::policy_from_handle(handle);
  return 0;
}

int32_t nrq_platform_policy_set_feature(void* handle, uint32_t feature,
                                        int32_t enabled) {
  auto* policy = nirq::platform_security::policy_from_handle(handle);
  if (policy == nullptr || feature == 0 || (feature & (feature - 1)) != 0) {
    return -NRQ_PLATFORM_ERR_INVALID;
  }
  if (enabled != 0) {
    policy->enabled |= feature;
  } else {
    policy->enabled &= ~feature;
    policy->required &= ~feature;
  }
  return 0;
}

int32_t nrq_platform_policy_require_feature(void* handle, uint32_t feature,
                                            int32_t required) {
  auto* policy = nirq::platform_security::policy_from_handle(handle);
  if (policy == nullptr || feature == 0 || (feature & (feature - 1)) != 0) {
    return -NRQ_PLATFORM_ERR_INVALID;
  }
  if (required != 0) {
    policy->enabled |= feature;
    policy->required |= feature;
  } else {
    policy->required &= ~feature;
  }
  return 0;
}

int32_t nrq_platform_policy_validate(const void* handle) {
  const auto* policy = nirq::platform_security::policy_from_handle(handle);
  if (policy == nullptr) return -NRQ_PLATFORM_ERR_INVALID;
  return nirq::platform_security::validate_policy(*policy);
}

int32_t nrq_platform_policy_effective(const void* handle,
                                      uint32_t* out_requested,
                                      uint32_t* out_effective,
                                      uint32_t* out_required) {
  const auto* policy = nirq::platform_security::policy_from_handle(handle);
  if (policy == nullptr) return -NRQ_PLATFORM_ERR_INVALID;
  if (out_requested != nullptr) *out_requested = policy->enabled;
  if (out_effective != nullptr) {
    *out_effective = nirq::platform_security::effective_for(*policy);
  }
  if (out_required != nullptr) *out_required = policy->required;
  return 0;
}

int32_t nrq_platform_policy_unavailable(const void* handle,
                                        uint32_t* out_unavailable) {
  const auto* policy = nirq::platform_security::policy_from_handle(handle);
  if (policy == nullptr || out_unavailable == nullptr) {
    return -NRQ_PLATFORM_ERR_INVALID;
  }
  *out_unavailable =
      policy->enabled & ~nirq::platform_security::supported_features();
  return 0;
}

const char* nrq_platform_policy_describe(const void* handle) {
  const auto* policy = nirq::platform_security::policy_from_handle(handle);
  if (policy == nullptr) return "invalid";
  // Fixed, non-sensitive diagnostic strings avoid allocation and reveal only
  // feature-bit classes.
  if ((policy->required & ~nirq::platform_security::supported_features()) != 0) {
    return "required_unavailable";
  }
  if ((policy->enabled & nirq::platform_security::supported_features()) == 0) {
    return policy->enabled == 0 ? "none" : "requested_unavailable";
  }
  return "enforced";
}
}  // extern "C"