// runtime/src/crypto_linux.cpp
// Linux OpenSSL crypto provider for Nirqoba S4.
//
// OpenSSL supplies all primitives and verification. The shared runtime adds
// HKDF composition, constant-time equality and key lifecycle above this layer.
// This file mirrors the Windows CNG provider contract but is not runtime-
// qualified unless Linux tests are run separately.

#if defined(__linux__)

#include <openssl/bio.h>
#include <openssl/crypto.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>
#include <openssl/x509_vfy.h>

#include <atomic>
#include <climits>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "crypto_provider.h"
#include "nirqoba/runtime/crypto.h"

namespace nirq::crypto {
namespace {

using MdCtxPtr = std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)>;
using CipherCtxPtr = std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)>;
using BioPtr = std::unique_ptr<BIO, decltype(&BIO_free)>;
using X509Ptr = std::unique_ptr<X509, decltype(&X509_free)>;
using StorePtr = std::unique_ptr<X509_STORE, decltype(&X509_STORE_free)>;
using PkeyPtr = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;

constexpr std::size_t kMaxPemBytes = 16u * 1024u * 1024u;
constexpr std::size_t kMaxHostnameBytes = 1024u;
constexpr std::size_t kMaxSpkiBytes = 64u * 1024u;
constexpr std::size_t kMaxSignatureBytes = 16u * 1024u;

bool valid_buffer(const uint8_t* data, std::size_t len) {
  return len == 0 || data != nullptr;
}

void secure_clear(void* destination, std::size_t bytes) {
  if (destination == nullptr || bytes == 0) return;
  volatile uint8_t* out = static_cast<volatile uint8_t*>(destination);
  for (std::size_t i = 0; i < bytes; ++i) out[i] = 0;
  std::atomic_thread_fence(std::memory_order_seq_cst);
}

bool hostname_within_limit(const char* hostname) {
  if (hostname == nullptr) return false;
  return std::memchr(hostname, '\0', kMaxHostnameBytes + 1) != nullptr;
}

int32_t hash_evp(const EVP_MD* md, const uint8_t* data, std::size_t len,
                 uint8_t* out, unsigned int expected) {
  if (md == nullptr || out == nullptr || !valid_buffer(data, len)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  MdCtxPtr ctx(EVP_MD_CTX_new(), &EVP_MD_CTX_free);
  if (!ctx) return NRQ_CRYPTO_ERR_PROVIDER;
  unsigned int written = 0;
  if (EVP_DigestInit_ex(ctx.get(), md, nullptr) != 1 ||
      (len != 0 && EVP_DigestUpdate(ctx.get(), data, len) != 1) ||
      EVP_DigestFinal_ex(ctx.get(), out, &written) != 1 ||
      written != expected) {
    return NRQ_CRYPTO_ERR_PROVIDER;
  }
  return NRQ_CRYPTO_OK;
}

int32_t hmac_evp(const EVP_MD* md, const uint8_t* key, std::size_t key_len,
                 const uint8_t* data, std::size_t data_len, uint8_t* out,
                 unsigned int expected) {
  if (md == nullptr || out == nullptr || !valid_buffer(key, key_len) ||
      !valid_buffer(data, data_len)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  if (key_len > static_cast<std::size_t>(INT_MAX) ||
      data_len > static_cast<std::size_t>(INT_MAX)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  unsigned int written = 0;
  if (HMAC(md, key_len == 0 ? nullptr : key, static_cast<int>(key_len),
           data_len == 0 ? nullptr : data, data_len, out, &written) ==
          nullptr ||
      written != expected) {
    ERR_clear_error();
    return NRQ_CRYPTO_ERR_PROVIDER;
  }
  return NRQ_CRYPTO_OK;
}

int32_t aead_seal_impl(const uint8_t key[32], const uint8_t nonce[12],
                       const uint8_t* aad, std::size_t aad_len,
                       const uint8_t* plain, std::size_t plain_len,
                       uint8_t* cipher, std::size_t cipher_cap,
                       uint8_t tag[16]) {
  if (key == nullptr || nonce == nullptr || tag == nullptr ||
      !valid_buffer(aad, aad_len) || !valid_buffer(plain, plain_len) ||
      (plain_len != 0 && cipher == nullptr)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  if (cipher_cap < plain_len) return NRQ_CRYPTO_ERR_BUFFER;
  if (plain_len > static_cast<std::size_t>(INT_MAX) ||
      aad_len > static_cast<std::size_t>(INT_MAX)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  CipherCtxPtr ctx(EVP_CIPHER_CTX_new(), &EVP_CIPHER_CTX_free);
  if (!ctx) return NRQ_CRYPTO_ERR_PROVIDER;
  if (EVP_EncryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, nullptr,
                         nullptr) != 1 ||
      EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, 12, nullptr) != 1 ||
      EVP_EncryptInit_ex(ctx.get(), nullptr, nullptr, key, nonce) != 1) {
    ERR_clear_error();
    return NRQ_CRYPTO_ERR_PROVIDER;
  }
  int written = 0;
  if (aad_len != 0 &&
      EVP_EncryptUpdate(ctx.get(), nullptr, &written, aad,
                        static_cast<int>(aad_len)) != 1) {
    ERR_clear_error();
    return NRQ_CRYPTO_ERR_PROVIDER;
  }
  if (plain_len != 0 &&
      EVP_EncryptUpdate(ctx.get(), cipher, &written, plain,
                        static_cast<int>(plain_len)) != 1) {
    ERR_clear_error();
    return NRQ_CRYPTO_ERR_PROVIDER;
  }
  int final_written = 0;
  uint8_t final_block[EVP_MAX_BLOCK_LENGTH];
  if (EVP_EncryptFinal_ex(ctx.get(), final_block, &final_written) != 1 ||
      final_written != 0 ||
      EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_GET_TAG, 16, tag) != 1) {
    ERR_clear_error();
    return NRQ_CRYPTO_ERR_PROVIDER;
  }
  return NRQ_CRYPTO_OK;
}

int32_t aead_open_impl(const uint8_t key[32], const uint8_t nonce[12],
                       const uint8_t* aad, std::size_t aad_len,
                       const uint8_t* cipher, std::size_t cipher_len,
                       const uint8_t tag[16], uint8_t* plain,
                       std::size_t plain_cap, std::size_t* out_plain_len) {
  if (key == nullptr || nonce == nullptr || tag == nullptr ||
      out_plain_len == nullptr || !valid_buffer(aad, aad_len) ||
      !valid_buffer(cipher, cipher_len) ||
      (cipher_len != 0 && plain == nullptr)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  *out_plain_len = 0;
  if (plain_cap < cipher_len) return NRQ_CRYPTO_ERR_BUFFER;
  if (cipher_len > static_cast<std::size_t>(INT_MAX) ||
      aad_len > static_cast<std::size_t>(INT_MAX)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  CipherCtxPtr ctx(EVP_CIPHER_CTX_new(), &EVP_CIPHER_CTX_free);
  if (!ctx) return NRQ_CRYPTO_ERR_PROVIDER;
  if (EVP_DecryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, nullptr,
                         nullptr) != 1 ||
      EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, 12, nullptr) != 1 ||
      EVP_DecryptInit_ex(ctx.get(), nullptr, nullptr, key, nonce) != 1) {
    ERR_clear_error();
    return NRQ_CRYPTO_ERR_PROVIDER;
  }
  int written = 0;
  if (aad_len != 0 &&
      EVP_DecryptUpdate(ctx.get(), nullptr, &written, aad,
                        static_cast<int>(aad_len)) != 1) {
    ERR_clear_error();
    return NRQ_CRYPTO_ERR_PROVIDER;
  }
  // Decrypt into a wiped staging buffer so a failed tag check never exposes
  // unauthenticated plaintext to the caller.
  std::vector<uint8_t> temporary;
  try {
    temporary.resize(cipher_len);
  } catch (const std::bad_alloc&) {
    ERR_clear_error();
    return NRQ_CRYPTO_ERR_CONFIG;
  }
  struct TemporaryWipe {
    std::vector<uint8_t>& bytes;
    ~TemporaryWipe() { secure_clear(bytes.data(), bytes.size()); }
  } wipe{temporary};
  if (cipher_len != 0 &&
      EVP_DecryptUpdate(ctx.get(), temporary.data(), &written, cipher,
                        static_cast<int>(cipher_len)) != 1) {
    ERR_clear_error();
    return NRQ_CRYPTO_ERR_PROVIDER;
  }
  if (EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_TAG, 16,
                          const_cast<uint8_t*>(tag)) != 1) {
    ERR_clear_error();
    return NRQ_CRYPTO_ERR_PROVIDER;
  }
  int final_written = 0;
  uint8_t final_block[EVP_MAX_BLOCK_LENGTH];
  if (EVP_DecryptFinal_ex(ctx.get(), final_block, &final_written) != 1 ||
      final_written != 0) {
    ERR_clear_error();
    return NRQ_CRYPTO_ERR_AUTH;
  }
  if (!temporary.empty()) {
    std::memcpy(plain, temporary.data(), temporary.size());
  }
  *out_plain_len = cipher_len;
  return NRQ_CRYPTO_OK;
}

int32_t verify_certificate_impl(const char* chain_pem, std::size_t chain_len,
                                const char* roots_pem, std::size_t roots_len,
                                const char* hostname) {
  if (chain_pem == nullptr || chain_len == 0 || roots_pem == nullptr ||
      roots_len == 0 || hostname == nullptr || hostname[0] == '\0') {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  if (chain_len > kMaxPemBytes || roots_len > kMaxPemBytes ||
      chain_len > static_cast<std::size_t>(INT_MAX) ||
      roots_len > static_cast<std::size_t>(INT_MAX) ||
      !hostname_within_limit(hostname)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  BioPtr chain_bio(BIO_new_mem_buf(chain_pem, static_cast<int>(chain_len)),
                   &BIO_free);
  BioPtr roots_bio(BIO_new_mem_buf(roots_pem, static_cast<int>(roots_len)),
                   &BIO_free);
  StorePtr store(X509_STORE_new(), &X509_STORE_free);
  if (!chain_bio || !roots_bio || !store) {
    ERR_clear_error();
    return NRQ_CRYPTO_ERR_INVALID;
  }

  // Load every certificate in the root bundle as a trust anchor.
  int roots_loaded = 0;
  while (X509* root = PEM_read_bio_X509(roots_bio.get(), nullptr, nullptr,
                                        nullptr)) {
    X509Ptr holder(root, &X509_free);
    if (X509_STORE_add_cert(store.get(), holder.get()) != 1) {
      ERR_clear_error();
      return NRQ_CRYPTO_ERR_INVALID;
    }
    ++roots_loaded;
  }
  ERR_clear_error();
  if (roots_loaded == 0) return NRQ_CRYPTO_ERR_INVALID;

  X509Ptr leaf(PEM_read_bio_X509(chain_bio.get(), nullptr, nullptr, nullptr),
               &X509_free);
  if (!leaf) {
    ERR_clear_error();
    return NRQ_CRYPTO_ERR_INVALID;
  }
  // Load intermediate certificates from the rest of the chain bundle.
  std::vector<X509Ptr> intermediates;
  while (X509* cert = PEM_read_bio_X509(chain_bio.get(), nullptr, nullptr,
                                        nullptr)) {
    intermediates.emplace_back(cert, &X509_free);
  }
  ERR_clear_error();

  X509_STORE_CTX* raw_ctx = X509_STORE_CTX_new();
  if (raw_ctx == nullptr) return NRQ_CRYPTO_ERR_PROVIDER;
  std::unique_ptr<X509_STORE_CTX, decltype(&X509_STORE_CTX_free)> ctx(
      raw_ctx, &X509_STORE_CTX_free);
  if (X509_STORE_CTX_init(ctx.get(), store.get(), leaf.get(), nullptr) != 1) {
    ERR_clear_error();
    return NRQ_CRYPTO_ERR_VERIFY;
  }
  STACK_OF(X509)* untrusted = sk_X509_new_null();
  if (untrusted == nullptr) return NRQ_CRYPTO_ERR_PROVIDER;
  for (auto& cert : intermediates) {
    sk_X509_push(untrusted, cert.get());
  }
  X509_STORE_CTX_set0_untrusted(ctx.get(), untrusted);
  // The context owns the untrusted stack; keep certificate objects alive.
  const int verified = X509_verify_cert(ctx.get());
  sk_X509_pop_free(untrusted, nullptr);
  if (verified != 1) {
    ERR_clear_error();
    return NRQ_CRYPTO_ERR_VERIFY;
  }
  if (X509_check_host(leaf.get(), hostname, 0, 0, nullptr) != 1 &&
      X509_check_ip_asc(leaf.get(), hostname, 0) != 1) {
    ERR_clear_error();
    return NRQ_CRYPTO_ERR_VERIFY;
  }
  return NRQ_CRYPTO_OK;
}

int32_t verify_rsa_pss_impl(const uint8_t* spki_der, std::size_t spki_len,
                            const uint8_t* data, std::size_t data_len,
                            const uint8_t* signature,
                            std::size_t signature_len) {
  if (spki_der == nullptr || spki_len == 0 || signature == nullptr ||
      signature_len == 0 || !valid_buffer(data, data_len)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  if (spki_len > kMaxSpkiBytes || signature_len > kMaxSignatureBytes ||
      spki_len > static_cast<std::size_t>(LONG_MAX) ||
      signature_len > static_cast<std::size_t>(LONG_MAX)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  const unsigned char* cursor = spki_der;
  PkeyPtr key(d2i_PUBKEY(nullptr, &cursor, static_cast<long>(spki_len)),
              &EVP_PKEY_free);
  if (!key) {
    ERR_clear_error();
    return NRQ_CRYPTO_ERR_INVALID;
  }
  if (EVP_PKEY_base_id(key.get()) != EVP_PKEY_RSA ||
      EVP_PKEY_bits(key.get()) < 2048) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  MdCtxPtr ctx(EVP_MD_CTX_new(), &EVP_MD_CTX_free);
  EVP_PKEY_CTX* pkey_ctx = nullptr;
  if (!ctx || EVP_DigestVerifyInit(ctx.get(), &pkey_ctx, EVP_sha256(), nullptr,
                                   key.get()) != 1 ||
      EVP_PKEY_CTX_set_rsa_padding(pkey_ctx, RSA_PKCS1_PSS_PADDING) <= 0 ||
      EVP_PKEY_CTX_set_rsa_pss_saltlen(pkey_ctx, 32) <= 0 ||
      EVP_PKEY_CTX_set_rsa_mgf1_md(pkey_ctx, EVP_sha256()) <= 0) {
    ERR_clear_error();
    return NRQ_CRYPTO_ERR_INVALID;
  }
  const int ok = EVP_DigestVerify(
      ctx.get(), signature, signature_len, data, data_len);
  ERR_clear_error();
  return ok == 1 ? NRQ_CRYPTO_OK : NRQ_CRYPTO_ERR_VERIFY;
}

}  // namespace

const ProviderInfo& provider_info() {
  static const ProviderInfo info{
      NRQ_CRYPTO_PROVIDER_OPENSSL,
      "openssl",
      OpenSSL_version(OPENSSL_VERSION),
      NRQ_CRYPTO_CAP_RANDOM | NRQ_CRYPTO_CAP_SHA256 | NRQ_CRYPTO_CAP_SHA512 |
          NRQ_CRYPTO_CAP_HMAC_SHA256 | NRQ_CRYPTO_CAP_HMAC_SHA512 |
          NRQ_CRYPTO_CAP_HKDF_SHA256 | NRQ_CRYPTO_CAP_AES256_GCM |
          NRQ_CRYPTO_CAP_CT_EQUAL | NRQ_CRYPTO_CAP_KEY_LIFECYCLE |
          NRQ_CRYPTO_CAP_CERT_VERIFY |
          NRQ_CRYPTO_CAP_RSA_PSS_SHA256_VERIFY,
  };
  return info;
}

int32_t sha256(const uint8_t* data, std::size_t len, uint8_t out[32]) {
  return hash_evp(EVP_sha256(), data, len, out, 32);
}

int32_t sha512(const uint8_t* data, std::size_t len, uint8_t out[64]) {
  return hash_evp(EVP_sha512(), data, len, out, 64);
}

int32_t random_bytes(uint8_t* out, std::size_t len) {
  constexpr std::size_t kMaxRandomRequest = 1024u * 1024u;
  if (len > kMaxRandomRequest) return NRQ_CRYPTO_ERR_INVALID;
  if (len == 0) return NRQ_CRYPTO_OK;
  if (out == nullptr) return NRQ_CRYPTO_ERR_INVALID;
  if (len > static_cast<std::size_t>(INT_MAX)) return NRQ_CRYPTO_ERR_INVALID;
  if (RAND_bytes(out, static_cast<int>(len)) != 1) {
    ERR_clear_error();
    return NRQ_CRYPTO_ERR_ENTROPY;
  }
  return NRQ_CRYPTO_OK;
}

int32_t hmac_sha256(const uint8_t* key, std::size_t key_len,
                    const uint8_t* data, std::size_t data_len,
                    uint8_t out[32]) {
  return hmac_evp(EVP_sha256(), key, key_len, data, data_len, out, 32);
}

int32_t hmac_sha512(const uint8_t* key, std::size_t key_len,
                    const uint8_t* data, std::size_t data_len,
                    uint8_t out[64]) {
  return hmac_evp(EVP_sha512(), key, key_len, data, data_len, out, 64);
}

int32_t aead_aes256_gcm_seal(const uint8_t key[32], const uint8_t nonce[12],
                             const uint8_t* aad, std::size_t aad_len,
                             const uint8_t* plain, std::size_t plain_len,
                             uint8_t* cipher, std::size_t cipher_cap,
                             uint8_t tag[16]) {
  return aead_seal_impl(key, nonce, aad, aad_len, plain, plain_len, cipher,
                        cipher_cap, tag);
}

int32_t aead_aes256_gcm_open(const uint8_t key[32], const uint8_t nonce[12],
                             const uint8_t* aad, std::size_t aad_len,
                             const uint8_t* cipher, std::size_t cipher_len,
                             const uint8_t tag[16], uint8_t* plain,
                             std::size_t plain_cap, std::size_t* out_plain_len) {
  return aead_open_impl(key, nonce, aad, aad_len, cipher, cipher_len, tag,
                        plain, plain_cap, out_plain_len);
}

int32_t verify_certificate(const char* chain_pem, std::size_t chain_len,
                           const char* roots_pem, std::size_t roots_len,
                           const char* hostname) {
  try {
    return verify_certificate_impl(chain_pem, chain_len, roots_pem, roots_len,
                                   hostname);
  } catch (const std::bad_alloc&) {
    ERR_clear_error();
    return NRQ_CRYPTO_ERR_CONFIG;
  } catch (...) {
    ERR_clear_error();
    return NRQ_CRYPTO_ERR_CONFIG;
  }
}

int32_t verify_rsa_pss_sha256(const uint8_t* spki_der, std::size_t spki_len,
                              const uint8_t* data, std::size_t data_len,
                              const uint8_t* signature,
                              std::size_t signature_len) {
  try {
    return verify_rsa_pss_impl(spki_der, spki_len, data, data_len, signature,
                               signature_len);
  } catch (const std::bad_alloc&) {
    ERR_clear_error();
    return NRQ_CRYPTO_ERR_CONFIG;
  } catch (...) {
    ERR_clear_error();
    return NRQ_CRYPTO_ERR_CONFIG;
  }
}

}  // namespace nirq::crypto

#endif  // __linux__
