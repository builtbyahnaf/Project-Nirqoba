// runtime/include/nirqoba/runtime/crypto.h
// Provider-backed cryptographic primitives, key lifecycle and verification ABI
// for Nirqoba S4 (1.247-beta).
//
// The runtime selects one reviewed platform provider at compile time:
//   Windows: CNG / BCrypt (bcrypt.lib, crypt32.lib)
//   Linux:   OpenSSL (libcrypto/libssl, already linked by the runtime)
//
// No fallback provider exists. If an algorithm or property is unavailable, the
// call returns NRQ_CRYPTO_ERR_UNSUPPORTED or NRQ_CRYPTO_ERR_PROVIDER instead of
// downgrading. Error values are positive status codes; NRQ_CRYPTO_OK is zero.
// No secret key material is written to diagnostics or error text.
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NRQ_CRYPTO_OK 0
#define NRQ_CRYPTO_ERR_INVALID 1
#define NRQ_CRYPTO_ERR_UNSUPPORTED 2
#define NRQ_CRYPTO_ERR_PROVIDER 3
#define NRQ_CRYPTO_ERR_ENTROPY 4
#define NRQ_CRYPTO_ERR_AUTH 5
#define NRQ_CRYPTO_ERR_BUFFER 6
#define NRQ_CRYPTO_ERR_KEY_STATE 7
#define NRQ_CRYPTO_ERR_KEY_EXPIRED 8
#define NRQ_CRYPTO_ERR_KEY_REVOKED 9
#define NRQ_CRYPTO_ERR_KEY_DESTROYED 10
#define NRQ_CRYPTO_ERR_NOT_EXPORTABLE 11
#define NRQ_CRYPTO_ERR_VERIFY 12
#define NRQ_CRYPTO_ERR_CONFIG 13

#define NRQ_CRYPTO_PROVIDER_NONE 0
#define NRQ_CRYPTO_PROVIDER_WINDOWS_CNG 1
#define NRQ_CRYPTO_PROVIDER_OPENSSL 2

#define NRQ_CRYPTO_CAP_RANDOM (1u << 0)
#define NRQ_CRYPTO_CAP_SHA256 (1u << 1)
#define NRQ_CRYPTO_CAP_SHA512 (1u << 2)
#define NRQ_CRYPTO_CAP_HMAC_SHA256 (1u << 3)
#define NRQ_CRYPTO_CAP_HMAC_SHA512 (1u << 4)
#define NRQ_CRYPTO_CAP_HKDF_SHA256 (1u << 5)
#define NRQ_CRYPTO_CAP_AES256_GCM (1u << 6)
#define NRQ_CRYPTO_CAP_CT_EQUAL (1u << 7)
#define NRQ_CRYPTO_CAP_KEY_LIFECYCLE (1u << 8)
#define NRQ_CRYPTO_CAP_CERT_VERIFY (1u << 9)
#define NRQ_CRYPTO_CAP_RSA_PSS_SHA256_VERIFY (1u << 10)

// Key algorithms and construction-specific limits.
#define NRQ_CRYPTO_KEY_AES256_GCM 1
#define NRQ_CRYPTO_KEY_HMAC_SHA256 2
#define NRQ_CRYPTO_KEY_HMAC_SHA512 3
#define NRQ_CRYPTO_KEY_AES256_GCM_BYTES 32
#define NRQ_CRYPTO_KEY_HMAC_SHA256_BYTES 32
#define NRQ_CRYPTO_KEY_HMAC_SHA512_BYTES 64
#define NRQ_CRYPTO_AEAD_NONCE_BYTES 12
#define NRQ_CRYPTO_AEAD_TAG_BYTES 16
#define NRQ_CRYPTO_HKDF_SHA256_MAX_OUTPUT 8160

#define NRQ_CRYPTO_KEY_FLAG_NONE 0u
#define NRQ_CRYPTO_KEY_FLAG_EXPORTABLE (1u << 0)

// Nonnegative key status values returned by nrq_crypto_key_status. Invalid
// handles return a negative NRQ_CRYPTO_ERR_* value.
#define NRQ_CRYPTO_KEY_STATUS_ACTIVE 0
#define NRQ_CRYPTO_KEY_STATUS_EXPIRED 1
#define NRQ_CRYPTO_KEY_STATUS_REVOKED 2
#define NRQ_CRYPTO_KEY_STATUS_DESTROYED 3

// Reports the compile-time selected provider and its advertised capabilities.
// Out parameters are optional. Returns NRQ_CRYPTO_OK or NRQ_CRYPTO_ERR_PROVIDER.
int32_t nrq_crypto_provider_info(int32_t* out_provider, const char** out_name,
                                 const char** out_version,
                                 uint32_t* out_capabilities);

// One-shot hash primitives backed by the provider. Empty input (len == 0) is
// valid; `data` may be null only when `len` is zero.
int32_t nrq_crypto_hash_sha256(const uint8_t* data, size_t len,
                               uint8_t out[32]);
int32_t nrq_crypto_hash_sha512(const uint8_t* data, size_t len,
                               uint8_t out[64]);

// Cryptographically secure random bytes from the OS/provider entropy source.
// Returns NRQ_CRYPTO_ERR_ENTROPY on provider failure; never falls back to a
// clock, counter, cycle estimate or non-cryptographic PRNG. `out` may be null
// only when `len` is zero; the implementation rejects lengths above 1 MiB.
int32_t nrq_crypto_random_bytes(uint8_t* out, size_t len);

// One-shot HMAC with explicit SHA-256/SHA-512. Keys may be zero length.
int32_t nrq_crypto_hmac_sha256(const uint8_t* key, size_t key_len,
                               const uint8_t* data, size_t data_len,
                               uint8_t out[32]);
int32_t nrq_crypto_hmac_sha512(const uint8_t* key, size_t key_len,
                               const uint8_t* data, size_t data_len,
                               uint8_t out[64]);

// RFC 5869 HKDF-SHA256 (extract + expand) composed from provider HMAC-SHA256.
// `out_len` must be in [1, 8160]. Empty salt is treated as 32 zero bytes.
int32_t nrq_crypto_hkdf_sha256(const uint8_t* salt, size_t salt_len,
                               const uint8_t* ikm, size_t ikm_len,
                               const uint8_t* info, size_t info_len,
                               uint8_t* out, size_t out_len);

// AES-256-GCM authenticated encryption. Nonce length is exactly 12 bytes and
// tag length is exactly 16 bytes. `cipher_cap` and `plain_cap` must be at least
// the input length. Decrypt returns NRQ_CRYPTO_ERR_AUTH when authentication
// fails and writes no plaintext on that path.
int32_t nrq_crypto_aead_aes256_gcm_seal(
    const uint8_t key[32], const uint8_t nonce[12], const uint8_t* aad,
    size_t aad_len, const uint8_t* plain, size_t plain_len, uint8_t* cipher,
    size_t cipher_cap, uint8_t tag[16]);
int32_t nrq_crypto_aead_aes256_gcm_open(
    const uint8_t key[32], const uint8_t nonce[12], const uint8_t* aad,
    size_t aad_len, const uint8_t* cipher, size_t cipher_len,
    const uint8_t tag[16], uint8_t* plain, size_t plain_cap,
    size_t* out_plain_len);

// Constant-time equality for equal-length byte strings. Returns 1 when equal
// and 0 when different; different lengths always return 0. Null pointers are
// treated as empty when the corresponding length is zero. This primitive makes
// no claim about how a caller uses the result.
int32_t nrq_crypto_constant_time_equal(const uint8_t* a, size_t a_len,
                                       const uint8_t* b, size_t b_len);

// ---------------------------------------------------------------------------
// Key lifecycle.
//
// Keys live in provider/runtime storage behind opaque handles. A handle is
// never caller-chosen and cannot be reconstructed from raw bytes. Key bytes
// are not returned by formatting or error paths. `export` succeeds only for a
// key created with NRQ_CRYPTO_KEY_FLAG_EXPORTABLE. Non-exportable keys remain
// inside the provider boundary for runtime use.
//
// `ttl_ms` < 0 means no expiry; 0 expires immediately; positive values are a
// monotonic millisecond lease. Derivation never extends a parent's expiry.
//
// Revocation invalidates future operations while an operation that already
// started completes. Destroy marks the handle destroyed, waits for in-flight
// operations to finish, best-effort zeroes runtime copies and frees storage.
// Zeroization is best-effort and cannot erase provider copies, registers, stack
// spills or external backups.
// ---------------------------------------------------------------------------

// Algorithms: NRQ_CRYPTO_KEY_AES256_GCM, NRQ_CRYPTO_KEY_HMAC_SHA256 or
// NRQ_CRYPTO_KEY_HMAC_SHA512. Unknown flags or algorithms are invalid.
int32_t nrq_crypto_key_generate(int32_t algorithm, uint32_t flags,
                                int64_t ttl_ms, void** out_key);
// Imports exact-length raw key bytes. HMAC keys accept 1..64 bytes for
// HMAC-SHA256 (or 32-byte generated form) and 1..128 bytes for HMAC-SHA512;
// AES-256-GCM requires exactly 32 bytes.
int32_t nrq_crypto_key_import(int32_t algorithm, uint32_t flags, int64_t ttl_ms,
                              const uint8_t* raw, size_t raw_len,
                              void** out_key);
// Derives a new key from an active parent key using HKDF-SHA256 over the
// parent's raw bytes as IKM. The child is independent and never outlives the
// parent's lease when the parent has an expiry.
int32_t nrq_crypto_key_derive_hkdf(const void* parent, const uint8_t* salt,
                                   size_t salt_len, const uint8_t* info,
                                   size_t info_len, int32_t algorithm,
                                   uint32_t flags, int64_t ttl_ms,
                                   void** out_key);
// Copies raw bytes out of an active exportable key. If `capacity` is too small
// or `out` is null, sets *out_len to the required size and returns
// NRQ_CRYPTO_ERR_BUFFER. Non-exportable keys return NRQ_CRYPTO_ERR_NOT_EXPORTABLE.
int32_t nrq_crypto_key_export(const void* key, uint8_t* out, size_t capacity,
                              size_t* out_len);
// Generates a fresh key of the same algorithm, revokes the old key and returns
// the replacement. If generation fails the old key stays active.
int32_t nrq_crypto_key_rotate(const void* key, uint32_t flags, int64_t ttl_ms,
                              void** out_new_key);
int32_t nrq_crypto_key_revoke(void* key);
int32_t nrq_crypto_key_destroy(void* key);
int32_t nrq_crypto_key_status(const void* key);
int32_t nrq_crypto_key_fingerprint_sha256(const void* key, uint8_t out[32]);

// Key-bound operations. The algorithm must match the key type: HMAC-SHA256
// requires NRQ_CRYPTO_KEY_HMAC_SHA256, HMAC-SHA512 requires
// NRQ_CRYPTO_KEY_HMAC_SHA512, and AEAD requires NRQ_CRYPTO_KEY_AES256_GCM.
int32_t nrq_crypto_key_hmac_sha256(const void* key, const uint8_t* data,
                                   size_t data_len, uint8_t out[32]);
int32_t nrq_crypto_key_hmac_sha512(const void* key, const uint8_t* data,
                                   size_t data_len, uint8_t out[64]);
int32_t nrq_crypto_key_aead_seal(const void* key, const uint8_t nonce[12],
                                 const uint8_t* aad, size_t aad_len,
                                 const uint8_t* plain, size_t plain_len,
                                 uint8_t* cipher, size_t cipher_cap,
                                 uint8_t tag[16]);
int32_t nrq_crypto_key_aead_open(const void* key, const uint8_t nonce[12],
                                 const uint8_t* aad, size_t aad_len,
                                 const uint8_t* cipher, size_t cipher_len,
                                 const uint8_t tag[16], uint8_t* plain,
                                 size_t plain_cap, size_t* out_plain_len);

// ---------------------------------------------------------------------------
// Verification facilities.
// ---------------------------------------------------------------------------

// Verifies a server certificate chain (PEM, first certificate is the leaf)
// against the supplied trust roots (PEM, one or more certificates) for
// `hostname` (DNS name or IP literal). System roots are not implicitly added
// when an explicit root bundle is supplied. Empty/missing roots or malformed
// input fails closed. Returns NRQ_CRYPTO_OK, NRQ_CRYPTO_ERR_VERIFY or
// NRQ_CRYPTO_ERR_INVALID; never returns success without chain and hostname
// verification. The provider validates validity time, usage and chain policy.
int32_t nrq_crypto_verify_certificate(const char* chain_pem, size_t chain_len,
                                      const char* roots_pem, size_t roots_len,
                                      const char* hostname);

// Verifies an RSASSA-PSS signature with SHA-256 and salt length 32 bytes over
// `data`. `spki_der` is a DER SubjectPublicKeyInfo containing an RSA public key
// of at least 2048 bits. Returns NRQ_CRYPTO_OK, NRQ_CRYPTO_ERR_VERIFY,
// NRQ_CRYPTO_ERR_UNSUPPORTED or NRQ_CRYPTO_ERR_INVALID. A valid signature
// proves integrity and key possession, not that the signed content is safe.
int32_t nrq_crypto_verify_rsa_pss_sha256(const uint8_t* spki_der,
                                         size_t spki_len, const uint8_t* data,
                                         size_t data_len,
                                         const uint8_t* signature,
                                         size_t signature_len);

#ifdef __cplusplus
}
#endif
