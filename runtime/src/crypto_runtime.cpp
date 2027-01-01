// runtime/src/crypto_runtime.cpp
// Shared S4 crypto runtime: public ABI dispatch, HKDF composition, constant-time
// comparison, provider metadata and key lifecycle.
//
// Provider primitive operations live in crypto_windows.cpp or crypto_linux.cpp.
// Key handles are pointers into an internal registry; caller-chosen identifiers,
// booleans or constructible structs are never trusted. Key bytes are held only
// in the runtime record until destroy() best-effort zeroes them.

#include "nirqoba/runtime/crypto.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "audit_internal.h"
#include "crypto_provider.h"

namespace {

int32_t audit_crypto_event(const char* event, const char* outcome,
                           const char* reason, const char* operation,
                           int64_t detail = 0) {
  return nirq::audit::emit_trusted(
      nirq::audit::Component::Crypto, event, outcome, reason, operation,
      nullptr, nullptr, nullptr, detail);
}

using Clock = std::chrono::steady_clock;

void secure_clear(void* destination, std::size_t bytes) {
  if (destination == nullptr || bytes == 0) return;
  volatile uint8_t* out = static_cast<volatile uint8_t*>(destination);
  for (std::size_t i = 0; i < bytes; ++i) out[i] = 0;
  std::atomic_thread_fence(std::memory_order_seq_cst);
}

bool valid_span(const uint8_t* data, std::size_t length) {
  return length == 0 || data != nullptr;
}

int32_t key_bytes_for_algorithm(int32_t algorithm, std::size_t& generated,
                                std::size_t& minimum_import,
                                std::size_t& maximum_import) {
  switch (algorithm) {
    case NRQ_CRYPTO_KEY_AES256_GCM:
      generated = NRQ_CRYPTO_KEY_AES256_GCM_BYTES;
      minimum_import = generated;
      maximum_import = generated;
      return NRQ_CRYPTO_OK;
    case NRQ_CRYPTO_KEY_HMAC_SHA256:
      generated = NRQ_CRYPTO_KEY_HMAC_SHA256_BYTES;
      minimum_import = 1;
      maximum_import = 64;
      return NRQ_CRYPTO_OK;
    case NRQ_CRYPTO_KEY_HMAC_SHA512:
      generated = NRQ_CRYPTO_KEY_HMAC_SHA512_BYTES;
      minimum_import = 1;
      maximum_import = 128;
      return NRQ_CRYPTO_OK;
    default:
      return NRQ_CRYPTO_ERR_INVALID;
  }
}

bool valid_key_flags(uint32_t flags) {
  return (flags & ~NRQ_CRYPTO_KEY_FLAG_EXPORTABLE) == 0;
}

bool valid_ttl(int64_t ttl_ms) { return ttl_ms >= -1; }

enum class KeyState { Active, Revoked, Destroyed };

struct KeyRecord {
  std::mutex mutex;
  std::condition_variable changed;
  KeyState state = KeyState::Active;
  int32_t algorithm = 0;
  uint32_t flags = 0;
  bool has_expiry = false;
  Clock::time_point expires_at{};
  std::vector<uint8_t> raw;
  std::uint64_t in_flight = 0;
  ~KeyRecord() { secure_clear(raw.data(), raw.size()); }
};

struct KeyRegistry {
  std::shared_mutex mutex;
  std::unordered_map<const void*, std::shared_ptr<KeyRecord>> records;
};

KeyRegistry& key_registry() {
  static KeyRegistry* registry = new KeyRegistry();
  return *registry;
}

std::shared_ptr<KeyRecord> lookup_key(const void* handle) {
  if (handle == nullptr) return nullptr;
  KeyRegistry& registry = key_registry();
  std::shared_lock<std::shared_mutex> lock(registry.mutex);
  const auto it = registry.records.find(handle);
  return it == registry.records.end() ? nullptr : it->second;
}

int32_t insert_key_record(std::shared_ptr<KeyRecord> record, void** out_key) {
  if (out_key == nullptr) return NRQ_CRYPTO_ERR_INVALID;
  *out_key = nullptr;
  if (!record) return NRQ_CRYPTO_ERR_CONFIG;
  KeyRegistry& registry = key_registry();
  std::unique_lock<std::shared_mutex> lock(registry.mutex);
  const void* handle = record.get();
  try {
    auto [it, inserted] =
        registry.records.emplace(handle, std::move(record));
    if (!inserted) return NRQ_CRYPTO_ERR_CONFIG;
    *out_key = const_cast<void*>(it->first);
    return NRQ_CRYPTO_OK;
  } catch (const std::bad_alloc&) {
    return NRQ_CRYPTO_ERR_CONFIG;
  }
}

int32_t key_status_locked(const KeyRecord& record) {
  if (record.state == KeyState::Destroyed) {
    return NRQ_CRYPTO_KEY_STATUS_DESTROYED;
  }
  if (record.state == KeyState::Revoked) {
    return NRQ_CRYPTO_KEY_STATUS_REVOKED;
  }
  if (record.has_expiry && Clock::now() >= record.expires_at) {
    return NRQ_CRYPTO_KEY_STATUS_EXPIRED;
  }
  return NRQ_CRYPTO_KEY_STATUS_ACTIVE;
}

int32_t acquire_key(const void* handle, std::shared_ptr<KeyRecord>& out) {
  std::shared_ptr<KeyRecord> record = lookup_key(handle);
  if (!record) return NRQ_CRYPTO_ERR_INVALID;
  std::lock_guard<std::mutex> lock(record->mutex);
  if (record->state == KeyState::Destroyed) {
    return NRQ_CRYPTO_ERR_KEY_DESTROYED;
  }
  if (record->state == KeyState::Revoked) {
    return NRQ_CRYPTO_ERR_KEY_REVOKED;
  }
  if (record->has_expiry && Clock::now() >= record->expires_at) {
    return NRQ_CRYPTO_ERR_KEY_EXPIRED;
  }
  ++record->in_flight;
  out = std::move(record);
  return NRQ_CRYPTO_OK;
}

class KeyLease {
 public:
  KeyLease() = default;
  ~KeyLease() { release(); }
  KeyLease(const KeyLease&) = delete;
  KeyLease& operator=(const KeyLease&) = delete;

  int32_t acquire(const void* handle) {
    int32_t status = acquire_key(handle, record_);
    if (status != NRQ_CRYPTO_OK) {
      record_.reset();
      return status;
    }
    held_ = true;
    return NRQ_CRYPTO_OK;
  }

  const KeyRecord* record() const { return record_.get(); }
  KeyRecord* record() { return record_.get(); }

  void release() {
    if (!held_ || !record_) return;
    held_ = false;
    std::lock_guard<std::mutex> lock(record_->mutex);
    if (record_->in_flight > 0) --record_->in_flight;
    if (record_->in_flight == 0) record_->changed.notify_all();
    record_.reset();
  }

 private:
  std::shared_ptr<KeyRecord> record_;
  bool held_ = false;
};

// Computes a monotonic deadline without overflowing the clock representation.
// TTLs that cannot be represented are rejected instead of wrapping into the
// past or undefined behavior.
bool expiry_deadline(int64_t ttl_ms, Clock::time_point& out) {
  if (ttl_ms < 0) return false;
  const auto current = Clock::now();
  const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
      Clock::time_point::max() - current);
  if (ttl_ms > remaining.count()) return false;
  out = current + std::chrono::milliseconds(ttl_ms);
  return true;
}

int32_t populate_expiry(KeyRecord& record, int64_t ttl_ms) {
  if (!valid_ttl(ttl_ms)) return NRQ_CRYPTO_ERR_INVALID;
  if (ttl_ms < 0) {
    record.has_expiry = false;
    return NRQ_CRYPTO_OK;
  }
  if (!expiry_deadline(ttl_ms, record.expires_at)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  record.has_expiry = true;
  return NRQ_CRYPTO_OK;
}

int32_t generate_raw_key(int32_t algorithm, std::vector<uint8_t>& raw) {
  std::size_t generated = 0;
  std::size_t minimum_import = 0;
  std::size_t maximum_import = 0;
  const int32_t length_status =
      key_bytes_for_algorithm(algorithm, generated, minimum_import,
                              maximum_import);
  if (length_status != NRQ_CRYPTO_OK) return length_status;
  try {
    raw.assign(generated, 0);
  } catch (const std::bad_alloc&) {
    return NRQ_CRYPTO_ERR_CONFIG;
  }
  const int32_t status = nirq::crypto::random_bytes(raw.data(), raw.size());
  if (status != NRQ_CRYPTO_OK) {
    secure_clear(raw.data(), raw.size());
    raw.clear();
    return status;
  }
  return NRQ_CRYPTO_OK;
}

int32_t hkdf_sha256_impl(const uint8_t* salt, std::size_t salt_len,
                         const uint8_t* ikm, std::size_t ikm_len,
                         const uint8_t* info, std::size_t info_len,
                         uint8_t* out, std::size_t out_len) {
  if (out == nullptr || out_len == 0 ||
      out_len > NRQ_CRYPTO_HKDF_SHA256_MAX_OUTPUT ||
      !valid_span(salt, salt_len) || !valid_span(ikm, ikm_len) ||
      !valid_span(info, info_len)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  static const uint8_t zero_salt[32] = {};
  const uint8_t* effective_salt = salt_len == 0 ? zero_salt : salt;
  const std::size_t effective_salt_len = salt_len == 0 ? 32 : salt_len;

  uint8_t prk[32];
  int32_t status = nirq::crypto::hmac_sha256(effective_salt,
                                             effective_salt_len, ikm, ikm_len,
                                             prk);
  if (status != NRQ_CRYPTO_OK) {
    secure_clear(prk, sizeof(prk));
    return status;
  }
  uint8_t previous[32];
  std::size_t previous_len = 0;
  std::vector<uint8_t> input;
  std::size_t written = 0;
  uint8_t counter = 1;
  while (written < out_len) {
    input.clear();
    if (info_len > std::numeric_limits<std::size_t>::max() -
                       previous_len - 1) {
      secure_clear(input.data(), input.size());
      secure_clear(prk, sizeof(prk));
      secure_clear(previous, sizeof(previous));
      return NRQ_CRYPTO_ERR_INVALID;
    }
    try {
      input.reserve(previous_len + info_len + 1);
      if (previous_len != 0) {
        input.insert(input.end(), previous, previous + previous_len);
      }
      if (info_len != 0) {
        input.insert(input.end(), info, info + info_len);
      }
      input.push_back(counter);
    } catch (...) {
      secure_clear(input.data(), input.size());
      secure_clear(prk, sizeof(prk));
      secure_clear(previous, sizeof(previous));
      return NRQ_CRYPTO_ERR_CONFIG;
    }
    status = nirq::crypto::hmac_sha256(prk, sizeof(prk), input.data(),
                                       input.size(), previous);
    if (status != NRQ_CRYPTO_OK) {
      secure_clear(input.data(), input.size());
      secure_clear(prk, sizeof(prk));
      secure_clear(previous, sizeof(previous));
      return status;
    }
    previous_len = sizeof(previous);
    const std::size_t chunk = std::min<std::size_t>(
        previous_len, out_len - written);
    std::memcpy(out + written, previous, chunk);
    written += chunk;
    if (counter == 255 && written < out_len) {
      secure_clear(input.data(), input.size());
      secure_clear(prk, sizeof(prk));
      secure_clear(previous, sizeof(previous));
      return NRQ_CRYPTO_ERR_INVALID;
    }
    ++counter;
  }
  secure_clear(input.data(), input.size());
  secure_clear(prk, sizeof(prk));
  secure_clear(previous, sizeof(previous));
  return NRQ_CRYPTO_OK;
}

}  // namespace

extern "C" {

int32_t nrq_crypto_provider_info(int32_t* out_provider, const char** out_name,
                                 const char** out_version,
                                 uint32_t* out_capabilities) {
  const nirq::crypto::ProviderInfo& info = nirq::crypto::provider_info();
  if (info.id == NRQ_CRYPTO_PROVIDER_NONE ||
      info.capabilities == 0) {
    (void)audit_crypto_event("crypto.provider_failure", "failure",
                             "provider_unavailable", "crypto.provider_info",
                             NRQ_CRYPTO_ERR_PROVIDER);
    return NRQ_CRYPTO_ERR_PROVIDER;
  }
  if (out_provider != nullptr) *out_provider = info.id;
  if (out_name != nullptr) *out_name = info.name;
  if (out_version != nullptr) *out_version = info.version;
  if (out_capabilities != nullptr) *out_capabilities = info.capabilities;
  return NRQ_CRYPTO_OK;
}

int32_t nrq_crypto_hash_sha256(const uint8_t* data, size_t len,
                               uint8_t out[32]) {
  return nirq::crypto::sha256(data, len, out);
}

int32_t nrq_crypto_hash_sha512(const uint8_t* data, size_t len,
                               uint8_t out[64]) {
  return nirq::crypto::sha512(data, len, out);
}

int32_t nrq_crypto_random_bytes(uint8_t* out, size_t len) {
  const int32_t status = nirq::crypto::random_bytes(out, len);
  if (status != NRQ_CRYPTO_OK) {
    (void)audit_crypto_event("crypto.csprng_failure", "failure",
                             "entropy_unavailable", "crypto.random_bytes",
                             status);
  }
  return status;
}

int32_t nrq_crypto_hmac_sha256(const uint8_t* key, size_t key_len,
                               const uint8_t* data, size_t data_len,
                               uint8_t out[32]) {
  return nirq::crypto::hmac_sha256(key, key_len, data, data_len, out);
}

int32_t nrq_crypto_hmac_sha512(const uint8_t* key, size_t key_len,
                               const uint8_t* data, size_t data_len,
                               uint8_t out[64]) {
  return nirq::crypto::hmac_sha512(key, key_len, data, data_len, out);
}

int32_t nrq_crypto_hkdf_sha256(const uint8_t* salt, size_t salt_len,
                               const uint8_t* ikm, size_t ikm_len,
                               const uint8_t* info, size_t info_len,
                               uint8_t* out, size_t out_len) {
  return hkdf_sha256_impl(salt, salt_len, ikm, ikm_len, info, info_len, out,
                          out_len);
}

int32_t nrq_crypto_aead_aes256_gcm_seal(
    const uint8_t key[32], const uint8_t nonce[12], const uint8_t* aad,
    size_t aad_len, const uint8_t* plain, size_t plain_len, uint8_t* cipher,
    size_t cipher_cap, uint8_t tag[16]) {
  return nirq::crypto::aead_aes256_gcm_seal(key, nonce, aad, aad_len, plain,
                                             plain_len, cipher, cipher_cap,
                                             tag);
}

int32_t nrq_crypto_aead_aes256_gcm_open(
    const uint8_t key[32], const uint8_t nonce[12], const uint8_t* aad,
    size_t aad_len, const uint8_t* cipher, size_t cipher_len,
    const uint8_t tag[16], uint8_t* plain, size_t plain_cap,
    size_t* out_plain_len) {
  return nirq::crypto::aead_aes256_gcm_open(
      key, nonce, aad, aad_len, cipher, cipher_len, tag, plain, plain_cap,
      out_plain_len);
}

int32_t nrq_crypto_constant_time_equal(const uint8_t* a, size_t a_len,
                                       const uint8_t* b, size_t b_len) {
  if (a_len != b_len) return 0;
  if (a_len == 0) return 1;
  if (a == nullptr || b == nullptr) return 0;
  volatile uint8_t difference = 0;
  for (size_t i = 0; i < a_len; ++i) {
    difference = static_cast<uint8_t>(difference | (a[i] ^ b[i]));
  }
  std::atomic_thread_fence(std::memory_order_seq_cst);
  return difference == 0 ? 1 : 0;
}

int32_t nrq_crypto_key_generate(int32_t algorithm, uint32_t flags,
                                int64_t ttl_ms, void** out_key) {
  if (out_key == nullptr) return NRQ_CRYPTO_ERR_INVALID;
  *out_key = nullptr;
  if (!valid_key_flags(flags) || !valid_ttl(ttl_ms)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  std::shared_ptr<KeyRecord> record;
  try {
    record = std::make_shared<KeyRecord>();
  } catch (const std::bad_alloc&) {
    return NRQ_CRYPTO_ERR_CONFIG;
  }
  int32_t status = generate_raw_key(algorithm, record->raw);
  if (status != NRQ_CRYPTO_OK) {
    (void)audit_crypto_event("crypto.key_generate", "failure",
                             "entropy_or_provider_failure",
                             "crypto.key_generate", status);
    return status;
  }
  record->algorithm = algorithm;
  record->flags = flags;
  status = populate_expiry(*record, ttl_ms);
  if (status != NRQ_CRYPTO_OK) {
    secure_clear(record->raw.data(), record->raw.size());
    (void)audit_crypto_event("crypto.key_generate", "failure",
                             "invalid_lifetime", "crypto.key_generate",
                             status);
    return status;
  }
  status = insert_key_record(std::move(record), out_key);
  (void)audit_crypto_event(
      "crypto.key_generate", status == NRQ_CRYPTO_OK ? "success" : "failure",
      status == NRQ_CRYPTO_OK ? "generated" : "registry_failure",
      "crypto.key_generate",
      static_cast<int64_t>(static_cast<uint32_t>(algorithm)) * 1000 +
          status);
  return status;
}

int32_t nrq_crypto_key_import(int32_t algorithm, uint32_t flags, int64_t ttl_ms,
                              const uint8_t* raw, size_t raw_len,
                              void** out_key) {
  if (out_key == nullptr) return NRQ_CRYPTO_ERR_INVALID;
  *out_key = nullptr;
  if (!valid_key_flags(flags) || !valid_ttl(ttl_ms) || raw == nullptr) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  std::size_t generated = 0;
  std::size_t minimum_import = 0;
  std::size_t maximum_import = 0;
  int32_t status = key_bytes_for_algorithm(algorithm, generated,
                                           minimum_import, maximum_import);
  if (status != NRQ_CRYPTO_OK) return status;
  if (raw_len < minimum_import || raw_len > maximum_import) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  std::shared_ptr<KeyRecord> record;
  try {
    record = std::make_shared<KeyRecord>();
    record->raw.assign(raw, raw + raw_len);
  } catch (const std::bad_alloc&) {
    return NRQ_CRYPTO_ERR_CONFIG;
  }
  record->algorithm = algorithm;
  record->flags = flags;
  status = populate_expiry(*record, ttl_ms);
  if (status != NRQ_CRYPTO_OK) {
    secure_clear(record->raw.data(), record->raw.size());
    (void)audit_crypto_event("crypto.key_import", "failure",
                             "invalid_lifetime", "crypto.key_import",
                             status);
    return status;
  }
  status = insert_key_record(std::move(record), out_key);
  (void)audit_crypto_event(
      "crypto.key_import", status == NRQ_CRYPTO_OK ? "success" : "failure",
      status == NRQ_CRYPTO_OK ? "imported" : "registry_failure",
      "crypto.key_import",
      static_cast<int64_t>(static_cast<uint32_t>(algorithm)) * 1000 +
          status);
  return status;
}

int32_t nrq_crypto_key_derive_hkdf(const void* parent, const uint8_t* salt,
                                   size_t salt_len, const uint8_t* info,
                                   size_t info_len, int32_t algorithm,
                                   uint32_t flags, int64_t ttl_ms,
                                   void** out_key) {
  if (out_key == nullptr) return NRQ_CRYPTO_ERR_INVALID;
  *out_key = nullptr;
  if (!valid_key_flags(flags) || !valid_ttl(ttl_ms) ||
      !valid_span(salt, salt_len) || !valid_span(info, info_len)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  std::size_t generated = 0;
  std::size_t minimum_import = 0;
  std::size_t maximum_import = 0;
  int32_t status = key_bytes_for_algorithm(algorithm, generated,
                                           minimum_import, maximum_import);
  if (status != NRQ_CRYPTO_OK) return status;

  KeyLease lease;
  status = lease.acquire(parent);
  if (status != NRQ_CRYPTO_OK) return status;
  const KeyRecord* parent_record = lease.record();
  if (parent_record->raw.size() < 16) return NRQ_CRYPTO_ERR_KEY_STATE;

  std::shared_ptr<KeyRecord> record;
  try {
    record = std::make_shared<KeyRecord>();
    record->raw.assign(generated, 0);
  } catch (const std::bad_alloc&) {
    return NRQ_CRYPTO_ERR_CONFIG;
  }
  status = nrq_crypto_hkdf_sha256(salt, salt_len, parent_record->raw.data(),
                                   parent_record->raw.size(), info, info_len,
                                   record->raw.data(), record->raw.size());
  if (status != NRQ_CRYPTO_OK) {
    secure_clear(record->raw.data(), record->raw.size());
    return status;
  }
  record->algorithm = algorithm;
  record->flags = flags;

  Clock::time_point child_expiry{};
  bool child_has_expiry = false;
  if (parent_record->has_expiry) {
    if (ttl_ms < 0) {
      child_has_expiry = true;
      child_expiry = parent_record->expires_at;
    } else {
      child_has_expiry = true;
      if (!expiry_deadline(ttl_ms, child_expiry) ||
          child_expiry > parent_record->expires_at) {
        secure_clear(record->raw.data(), record->raw.size());
        return NRQ_CRYPTO_ERR_INVALID;
      }
    }
  } else if (ttl_ms >= 0) {
    child_has_expiry = true;
    if (!expiry_deadline(ttl_ms, child_expiry)) {
      secure_clear(record->raw.data(), record->raw.size());
      return NRQ_CRYPTO_ERR_INVALID;
    }
  }
  record->has_expiry = child_has_expiry;
  record->expires_at = child_expiry;
  lease.release();
  return insert_key_record(std::move(record), out_key);
}

int32_t nrq_crypto_key_export(const void* key, uint8_t* out, size_t capacity,
                              size_t* out_len) {
  if (out_len == nullptr) return NRQ_CRYPTO_ERR_INVALID;
  *out_len = 0;
  KeyLease lease;
  const int32_t status = lease.acquire(key);
  if (status != NRQ_CRYPTO_OK) return status;
  const KeyRecord* record = lease.record();
  if ((record->flags & NRQ_CRYPTO_KEY_FLAG_EXPORTABLE) == 0) {
    (void)audit_crypto_event("crypto.key_export_denied", "denied",
                             "not_exportable", "crypto.key_export",
                             NRQ_CRYPTO_ERR_NOT_EXPORTABLE);
    return NRQ_CRYPTO_ERR_NOT_EXPORTABLE;
  }
  *out_len = record->raw.size();
  if (out == nullptr || capacity < record->raw.size()) {
    return NRQ_CRYPTO_ERR_BUFFER;
  }
  std::memcpy(out, record->raw.data(), record->raw.size());
  return NRQ_CRYPTO_OK;
}

int32_t nrq_crypto_key_rotate(const void* key, uint32_t flags, int64_t ttl_ms,
                              void** out_new_key) {
  if (out_new_key == nullptr) return NRQ_CRYPTO_ERR_INVALID;
  *out_new_key = nullptr;
  if (!valid_key_flags(flags) || !valid_ttl(ttl_ms)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  KeyLease lease;
  int32_t status = lease.acquire(key);
  if (status != NRQ_CRYPTO_OK) return status;
  KeyRecord* old_record = lease.record();
  std::vector<uint8_t> replacement;
  status = generate_raw_key(old_record->algorithm, replacement);
  if (status != NRQ_CRYPTO_OK) return status;

  std::shared_ptr<KeyRecord> record;
  try {
    record = std::make_shared<KeyRecord>();
    record->raw = std::move(replacement);
  } catch (const std::bad_alloc&) {
    secure_clear(replacement.data(), replacement.size());
    return NRQ_CRYPTO_ERR_CONFIG;
  }
  record->algorithm = old_record->algorithm;
  record->flags = flags;
  status = populate_expiry(*record, ttl_ms);
  if (status != NRQ_CRYPTO_OK) {
    secure_clear(record->raw.data(), record->raw.size());
    return status;
  }
  status = insert_key_record(std::move(record), out_new_key);
  if (status == NRQ_CRYPTO_OK) {
    std::lock_guard<std::mutex> lock(old_record->mutex);
    if (old_record->state == KeyState::Active) {
      old_record->state = KeyState::Revoked;
    }
  }
  lease.release();
  (void)audit_crypto_event(
      "crypto.key_rotate", status == NRQ_CRYPTO_OK ? "success" : "failure",
      status == NRQ_CRYPTO_OK ? "rotated" : "registry_failure",
      "crypto.key_rotate", status);
  return status;
}

int32_t nrq_crypto_key_revoke(void* key) {
  std::shared_ptr<KeyRecord> record = lookup_key(key);
  if (!record) return NRQ_CRYPTO_ERR_INVALID;
  int32_t status = NRQ_CRYPTO_OK;
  {
    std::lock_guard<std::mutex> lock(record->mutex);
    if (record->state == KeyState::Destroyed) {
      status = NRQ_CRYPTO_ERR_KEY_DESTROYED;
    } else {
      record->state = KeyState::Revoked;
    }
  }
  (void)audit_crypto_event(
      "crypto.key_revoke", status == NRQ_CRYPTO_OK ? "success" : "failure",
      status == NRQ_CRYPTO_OK ? "revoked" : "destroyed",
      "crypto.key_revoke", status);
  return status;
}

int32_t nrq_crypto_key_destroy(void* key) {
  std::shared_ptr<KeyRecord> record = lookup_key(key);
  if (!record) return NRQ_CRYPTO_ERR_INVALID;
  {
    std::unique_lock<std::mutex> lock(record->mutex);
    if (record->state == KeyState::Destroyed) return NRQ_CRYPTO_OK;
    record->state = KeyState::Destroyed;
    record->changed.wait(lock,
                         [&] { return record->in_flight == 0; });
    secure_clear(record->raw.data(), record->raw.size());
    record->raw.clear();
    try {
      record->raw.shrink_to_fit();
    } catch (...) {
      // Best-effort release; the wiped key record stays valid regardless.
    }
  }
  (void)audit_crypto_event("crypto.key_destroy", "success", "destroyed",
                           "crypto.key_destroy");
  return NRQ_CRYPTO_OK;
}

int32_t nrq_crypto_key_status(const void* key) {
  std::shared_ptr<KeyRecord> record = lookup_key(key);
  if (!record) return -NRQ_CRYPTO_ERR_INVALID;
  std::lock_guard<std::mutex> lock(record->mutex);
  return key_status_locked(*record);
}

int32_t nrq_crypto_key_fingerprint_sha256(const void* key, uint8_t out[32]) {
  if (out == nullptr) return NRQ_CRYPTO_ERR_INVALID;
  KeyLease lease;
  int32_t status = lease.acquire(key);
  if (status != NRQ_CRYPTO_OK) return status;
  const KeyRecord* record = lease.record();
  return nirq::crypto::sha256(record->raw.data(), record->raw.size(), out);
}

int32_t nrq_crypto_key_hmac_sha256(const void* key, const uint8_t* data,
                                   size_t data_len, uint8_t out[32]) {
  KeyLease lease;
  int32_t status = lease.acquire(key);
  if (status != NRQ_CRYPTO_OK) return status;
  const KeyRecord* record = lease.record();
  if (record->algorithm != NRQ_CRYPTO_KEY_HMAC_SHA256) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  if (!valid_span(data, data_len)) return NRQ_CRYPTO_ERR_INVALID;
  return nirq::crypto::hmac_sha256(record->raw.data(), record->raw.size(),
                                    data, data_len, out);
}

int32_t nrq_crypto_key_hmac_sha512(const void* key, const uint8_t* data,
                                   size_t data_len, uint8_t out[64]) {
  KeyLease lease;
  int32_t status = lease.acquire(key);
  if (status != NRQ_CRYPTO_OK) return status;
  const KeyRecord* record = lease.record();
  if (record->algorithm != NRQ_CRYPTO_KEY_HMAC_SHA512) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  if (!valid_span(data, data_len)) return NRQ_CRYPTO_ERR_INVALID;
  return nirq::crypto::hmac_sha512(record->raw.data(), record->raw.size(),
                                    data, data_len, out);
}

int32_t nrq_crypto_key_aead_seal(const void* key, const uint8_t nonce[12],
                                 const uint8_t* aad, size_t aad_len,
                                 const uint8_t* plain, size_t plain_len,
                                 uint8_t* cipher, size_t cipher_cap,
                                 uint8_t tag[16]) {
  KeyLease lease;
  int32_t status = lease.acquire(key);
  if (status != NRQ_CRYPTO_OK) return status;
  const KeyRecord* record = lease.record();
  if (record->algorithm != NRQ_CRYPTO_KEY_AES256_GCM) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  return nirq::crypto::aead_aes256_gcm_seal(
      record->raw.data(), nonce, aad, aad_len, plain, plain_len, cipher,
      cipher_cap, tag);
}

int32_t nrq_crypto_key_aead_open(const void* key, const uint8_t nonce[12],
                                 const uint8_t* aad, size_t aad_len,
                                 const uint8_t* cipher, size_t cipher_len,
                                 const uint8_t tag[16], uint8_t* plain,
                                 size_t plain_cap, size_t* out_plain_len) {
  KeyLease lease;
  int32_t status = lease.acquire(key);
  if (status != NRQ_CRYPTO_OK) return status;
  const KeyRecord* record = lease.record();
  if (record->algorithm != NRQ_CRYPTO_KEY_AES256_GCM) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  const int32_t open_status = nirq::crypto::aead_aes256_gcm_open(
      record->raw.data(), nonce, aad, aad_len, cipher, cipher_len, tag, plain,
      plain_cap, out_plain_len);
  if (open_status == NRQ_CRYPTO_ERR_AUTH) {
    (void)audit_crypto_event("crypto.aead_auth_failure", "failure",
                             "authentication_failed",
                             "crypto.key_aead_open", open_status);
  }
  return open_status;
}

int32_t nrq_crypto_verify_certificate(const char* chain_pem, size_t chain_len,
                                      const char* roots_pem, size_t roots_len,
                                      const char* hostname) {
  const int32_t status = nirq::crypto::verify_certificate(
      chain_pem, chain_len, roots_pem, roots_len, hostname);
  if (status != NRQ_CRYPTO_OK) {
    (void)audit_crypto_event("crypto.certificate_verify_failure", "failure",
                             "verification_failed",
                             "crypto.verify_certificate", status);
  }
  return status;
}

int32_t nrq_crypto_verify_rsa_pss_sha256(const uint8_t* spki_der,
                                         size_t spki_len, const uint8_t* data,
                                         size_t data_len,
                                         const uint8_t* signature,
                                         size_t signature_len) {
  const int32_t status = nirq::crypto::verify_rsa_pss_sha256(
      spki_der, spki_len, data, data_len, signature, signature_len);
  if (status != NRQ_CRYPTO_OK) {
    (void)audit_crypto_event("crypto.signature_verify_failure", "failure",
                             "verification_failed",
                             "crypto.verify_rsa_pss_sha256", status);
  }
  return status;
}

}  // extern "C"
