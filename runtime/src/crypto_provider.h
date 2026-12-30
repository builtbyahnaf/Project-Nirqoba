// runtime/src/crypto_provider.h
// Internal provider interface for the S4 crypto runtime.
//
// One backend is compiled into the runtime for each platform: CNG/BCrypt on
// Windows and OpenSSL on Linux. The public ABI in crypto.h dispatches to these
// functions without an insecure fallback. The shared runtime adds HKDF,
// constant-time comparison, key lifecycle and error mapping above the provider.
#pragma once

#include <cstddef>
#include <cstdint>

namespace nirq::crypto {

struct ProviderInfo {
  int32_t id = 0;
  const char* name = "none";
  const char* version = "";
  uint32_t capabilities = 0;
};

const ProviderInfo& provider_info();

int32_t sha256(const uint8_t* data, std::size_t len, uint8_t out[32]);
int32_t sha512(const uint8_t* data, std::size_t len, uint8_t out[64]);
int32_t random_bytes(uint8_t* out, std::size_t len);

int32_t hmac_sha256(const uint8_t* key, std::size_t key_len,
                    const uint8_t* data, std::size_t data_len,
                    uint8_t out[32]);
int32_t hmac_sha512(const uint8_t* key, std::size_t key_len,
                    const uint8_t* data, std::size_t data_len,
                    uint8_t out[64]);

int32_t aead_aes256_gcm_seal(const uint8_t key[32], const uint8_t nonce[12],
                             const uint8_t* aad, std::size_t aad_len,
                             const uint8_t* plain, std::size_t plain_len,
                             uint8_t* cipher, std::size_t cipher_cap,
                             uint8_t tag[16]);
int32_t aead_aes256_gcm_open(const uint8_t key[32], const uint8_t nonce[12],
                             const uint8_t* aad, std::size_t aad_len,
                             const uint8_t* cipher, std::size_t cipher_len,
                             const uint8_t tag[16], uint8_t* plain,
                             std::size_t plain_cap, std::size_t* out_plain_len);

int32_t verify_certificate(const char* chain_pem, std::size_t chain_len,
                           const char* roots_pem, std::size_t roots_len,
                           const char* hostname);
int32_t verify_rsa_pss_sha256(const uint8_t* spki_der, std::size_t spki_len,
                              const uint8_t* data, std::size_t data_len,
                              const uint8_t* signature,
                              std::size_t signature_len);

}  // namespace nirq::crypto
