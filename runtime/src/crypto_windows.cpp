// runtime/src/crypto_windows.cpp
// Windows CNG / BCrypt crypto provider for Nirqoba S4.
//
// All primitives are provided by the Windows platform cryptographic provider.
// No symmetric cipher, hash or signature algorithm is implemented here.
// Certificate validation uses Crypt32 chain policy with an exclusive trust
// store when explicit roots are supplied.

#ifndef _WIN32
#  error "crypto_windows.cpp is the Windows-only crypto provider."
#endif

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "crypto_provider.h"
#include "nirqoba/runtime/crypto.h"

namespace nirq::crypto {
namespace {

bool nt_ok(NTSTATUS status) { return status >= 0; }

struct AlgorithmHandle {
  BCRYPT_ALG_HANDLE handle = nullptr;
  ~AlgorithmHandle() {
    if (handle != nullptr) BCryptCloseAlgorithmProvider(handle, 0);
  }
};

struct HashHandle {
  BCRYPT_HASH_HANDLE handle = nullptr;
  ~HashHandle() {
    if (handle != nullptr) BCryptDestroyHash(handle);
  }
};

struct KeyHandle {
  BCRYPT_KEY_HANDLE handle = nullptr;
  ~KeyHandle() {
    if (handle != nullptr) BCryptDestroyKey(handle);
  }
};

int32_t hash_with_algorithm(LPCWSTR algorithm, const uint8_t* data,
                            std::size_t len, uint8_t* out, DWORD out_len) {
  if (out == nullptr) return NRQ_CRYPTO_ERR_INVALID;
  if (len != 0 && data == nullptr) return NRQ_CRYPTO_ERR_INVALID;
  if (len > static_cast<std::size_t>(ULONG_MAX)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  AlgorithmHandle alg;
  if (!nt_ok(BCryptOpenAlgorithmProvider(&alg.handle, algorithm, nullptr, 0))) {
    return NRQ_CRYPTO_ERR_PROVIDER;
  }
  HashHandle hash;
  if (!nt_ok(BCryptCreateHash(alg.handle, &hash.handle, nullptr, 0, nullptr, 0,
                              0))) {
    return NRQ_CRYPTO_ERR_PROVIDER;
  }
  if (len != 0 &&
      !nt_ok(BCryptHashData(hash.handle, const_cast<PUCHAR>(data),
                            static_cast<ULONG>(len), 0))) {
    return NRQ_CRYPTO_ERR_PROVIDER;
  }
  if (!nt_ok(BCryptFinishHash(hash.handle, out, out_len, 0))) {
    return NRQ_CRYPTO_ERR_PROVIDER;
  }
  return NRQ_CRYPTO_OK;
}

int32_t hmac_with_algorithm(LPCWSTR algorithm, const uint8_t* key,
                            std::size_t key_len, const uint8_t* data,
                            std::size_t data_len, uint8_t* out,
                            DWORD out_len) {
  if (out == nullptr) return NRQ_CRYPTO_ERR_INVALID;
  if (key_len != 0 && key == nullptr) return NRQ_CRYPTO_ERR_INVALID;
  if (data_len != 0 && data == nullptr) return NRQ_CRYPTO_ERR_INVALID;
  if (key_len > static_cast<std::size_t>(ULONG_MAX) ||
      data_len > static_cast<std::size_t>(ULONG_MAX)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  AlgorithmHandle alg;
  if (!nt_ok(BCryptOpenAlgorithmProvider(&alg.handle, algorithm, nullptr,
                                         BCRYPT_ALG_HANDLE_HMAC_FLAG))) {
    return NRQ_CRYPTO_ERR_UNSUPPORTED;
  }
  HashHandle hash;
  if (!nt_ok(BCryptCreateHash(
          alg.handle, &hash.handle, nullptr, 0, const_cast<PUCHAR>(key),
          static_cast<ULONG>(key_len), 0))) {
    return NRQ_CRYPTO_ERR_PROVIDER;
  }
  if (data_len != 0 &&
      !nt_ok(BCryptHashData(hash.handle, const_cast<PUCHAR>(data),
                            static_cast<ULONG>(data_len), 0))) {
    return NRQ_CRYPTO_ERR_PROVIDER;
  }
  if (!nt_ok(BCryptFinishHash(hash.handle, out, out_len, 0))) {
    return NRQ_CRYPTO_ERR_PROVIDER;
  }
  return NRQ_CRYPTO_OK;
}

bool parse_certificates(const char* text, std::size_t len,
                        std::vector<std::vector<uint8_t>>& out) {
  out.clear();
  if (text == nullptr || len == 0) return false;
  const std::string input(text, len);
  const std::string begin_marker = "-----BEGIN CERTIFICATE-----";
  const std::string end_marker = "-----END CERTIFICATE-----";
  std::size_t position = 0;
  bool found_pem = false;
  while (true) {
    const std::size_t begin = input.find(begin_marker, position);
    if (begin == std::string::npos) break;
    found_pem = true;
    const std::size_t end = input.find(end_marker, begin + begin_marker.size());
    if (end == std::string::npos) return false;
    const std::size_t block_end = end + end_marker.size();
    const std::string block = input.substr(begin, block_end - begin);
    DWORD der_size = 0;
    if (!CryptStringToBinaryA(block.c_str(), static_cast<DWORD>(block.size()),
                              CRYPT_STRING_BASE64HEADER, nullptr, &der_size,
                              nullptr, nullptr) ||
        der_size == 0) {
      return false;
    }
    std::vector<uint8_t> der(der_size);
    if (!CryptStringToBinaryA(block.c_str(), static_cast<DWORD>(block.size()),
                              CRYPT_STRING_BASE64HEADER, der.data(),
                              &der_size, nullptr, nullptr)) {
      return false;
    }
    der.resize(der_size);
    out.push_back(std::move(der));
    position = block_end;
  }
  if (!found_pem) {
    // Accept one raw DER certificate when no PEM armor is present.
    out.emplace_back(input.begin(), input.end());
  }
  return !out.empty();
}

HCERTSTORE store_from_certificates(
    const std::vector<std::vector<uint8_t>>& certificates) {
  HCERTSTORE store = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0,
                                   CERT_STORE_CREATE_NEW_FLAG, nullptr);
  if (store == nullptr) return nullptr;
  for (const auto& der : certificates) {
    if (!CertAddEncodedCertificateToStore(
            store, X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, der.data(),
            static_cast<DWORD>(der.size()), CERT_STORE_ADD_ALWAYS, nullptr)) {
      CertCloseStore(store, 0);
      return nullptr;
    }
  }
  return store;
}

bool wide_from_utf8(const char* text, std::wstring& out) {
  if (text == nullptr) return false;
  const int needed =
      MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, nullptr, 0);
  if (needed <= 0) return false;
  out.resize(static_cast<std::size_t>(needed - 1));
  if (needed > 1) {
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1,
                               out.data(), needed) == needed;
  }
  return true;
}

int32_t verify_certificate_impl(const char* chain_pem, std::size_t chain_len,
                                const char* roots_pem, std::size_t roots_len,
                                const char* hostname) {
  if (chain_pem == nullptr || chain_len == 0 || roots_pem == nullptr ||
      roots_len == 0 || hostname == nullptr || hostname[0] == '\0') {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  std::wstring wide_host;
  if (!wide_from_utf8(hostname, wide_host)) return NRQ_CRYPTO_ERR_INVALID;

  std::vector<std::vector<uint8_t>> chain_der;
  std::vector<std::vector<uint8_t>> roots_der;
  if (!parse_certificates(chain_pem, chain_len, chain_der) ||
      !parse_certificates(roots_pem, roots_len, roots_der)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  HCERTSTORE chain_store = store_from_certificates(chain_der);
  HCERTSTORE roots_store = store_from_certificates(roots_der);
  if (chain_store == nullptr || roots_store == nullptr) {
    if (chain_store != nullptr) CertCloseStore(chain_store, 0);
    if (roots_store != nullptr) CertCloseStore(roots_store, 0);
    return NRQ_CRYPTO_ERR_INVALID;
  }

  PCCERT_CONTEXT leaf = CertEnumCertificatesInStore(chain_store, nullptr);
  if (leaf == nullptr) {
    CertCloseStore(chain_store, 0);
    CertCloseStore(roots_store, 0);
    return NRQ_CRYPTO_ERR_INVALID;
  }

  CERT_CHAIN_ENGINE_CONFIG engine_config{};
  engine_config.cbSize = sizeof(engine_config);
  engine_config.hExclusiveRoot = roots_store;
#ifdef CERT_CHAIN_EXCLUSIVE_ENABLE_CA_FLAG
  engine_config.dwExclusiveFlags = CERT_CHAIN_EXCLUSIVE_ENABLE_CA_FLAG;
#endif
  engine_config.dwFlags = CERT_CHAIN_DISABLE_AUTH_ROOT_AUTO_UPDATE;
  HCERTCHAINENGINE engine = nullptr;
  if (!CertCreateCertificateChainEngine(&engine_config, &engine)) {
    CertFreeCertificateContext(leaf);
    CertCloseStore(chain_store, 0);
    CertCloseStore(roots_store, 0);
    return NRQ_CRYPTO_ERR_VERIFY;
  }

  CERT_CHAIN_PARA chain_para{};
  chain_para.cbSize = sizeof(chain_para);
  PCCERT_CHAIN_CONTEXT chain = nullptr;
  const BOOL built = CertGetCertificateChain(
      engine, leaf, nullptr, chain_store, &chain_para, 0, nullptr, &chain);
  int32_t result = NRQ_CRYPTO_ERR_VERIFY;
  if (built && chain != nullptr) {
    CERT_CHAIN_POLICY_PARA policy{};
    policy.cbSize = sizeof(policy);
    policy.dwFlags = 0;
    SSL_EXTRA_CERT_CHAIN_POLICY_PARA ssl_extra{};
    ssl_extra.cbSize = sizeof(ssl_extra);
    ssl_extra.dwAuthType = AUTHTYPE_SERVER;
    ssl_extra.fdwChecks = 0;
    ssl_extra.pwszServerName = wide_host.data();
    policy.pvExtraPolicyPara = &ssl_extra;
    CERT_CHAIN_POLICY_STATUS policy_status{};
    policy_status.cbSize = sizeof(policy_status);
    const BOOL policy_ok = CertVerifyCertificateChainPolicy(
        CERT_CHAIN_POLICY_SSL, chain, &policy, &policy_status);
    if (policy_ok && policy_status.dwError == 0) {
      result = NRQ_CRYPTO_OK;
    }
    CertFreeCertificateChain(chain);
  }
  if (engine != nullptr) CertFreeCertificateChainEngine(engine);
  CertFreeCertificateContext(leaf);
  CertCloseStore(chain_store, 0);
  CertCloseStore(roots_store, 0);
  return result;
}

int32_t verify_rsa_pss_impl(const uint8_t* spki_der, std::size_t spki_len,
                            const uint8_t* data, std::size_t data_len,
                            const uint8_t* signature,
                            std::size_t signature_len) {
  if (spki_der == nullptr || spki_len == 0 || signature == nullptr ||
      signature_len == 0 || (data_len != 0 && data == nullptr)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  if (spki_len > static_cast<std::size_t>(ULONG_MAX) ||
      signature_len > static_cast<std::size_t>(ULONG_MAX) ||
      data_len > static_cast<std::size_t>(ULONG_MAX)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }

  CERT_PUBLIC_KEY_INFO* public_info = nullptr;
  DWORD public_info_size = 0;
  if (!CryptDecodeObjectEx(X509_ASN_ENCODING, X509_PUBLIC_KEY_INFO, spki_der,
                           static_cast<DWORD>(spki_len),
                           CRYPT_DECODE_ALLOC_FLAG, nullptr, &public_info,
                           &public_info_size)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  if (public_info == nullptr || public_info->Algorithm.pszObjId == nullptr ||
      std::strcmp(public_info->Algorithm.pszObjId, szOID_RSA_RSA) != 0) {
    if (public_info != nullptr) LocalFree(public_info);
    return NRQ_CRYPTO_ERR_UNSUPPORTED;
  }

  CERT_PUBLIC_KEY_INFO* rsa_spki = public_info;
  BYTE* csp_blob = nullptr;
  DWORD csp_blob_size = 0;
  const BOOL decoded_rsa = CryptDecodeObjectEx(
      X509_ASN_ENCODING, RSA_CSP_PUBLICKEYBLOB, rsa_spki->PublicKey.pbData,
      rsa_spki->PublicKey.cbData, CRYPT_DECODE_ALLOC_FLAG, nullptr, &csp_blob,
      &csp_blob_size);
  LocalFree(public_info);
  if (!decoded_rsa || csp_blob == nullptr ||
      csp_blob_size < sizeof(PUBLICKEYSTRUC) + sizeof(RSAPUBKEY)) {
    if (csp_blob != nullptr) LocalFree(csp_blob);
    return NRQ_CRYPTO_ERR_INVALID;
  }

  const auto* key_struct = reinterpret_cast<const PUBLICKEYSTRUC*>(csp_blob);
  const auto* rsa_pub =
      reinterpret_cast<const RSAPUBKEY*>(csp_blob + sizeof(PUBLICKEYSTRUC));
  const DWORD expected_modulus = rsa_pub->bitlen / 8;
  const BYTE* modulus =
      csp_blob + sizeof(PUBLICKEYSTRUC) + sizeof(RSAPUBKEY);
  if (key_struct->bType != PUBLICKEYBLOB ||
      (key_struct->aiKeyAlg != CALG_RSA_KEYX &&
       key_struct->aiKeyAlg != CALG_RSA_SIGN) ||
      rsa_pub->magic != 0x32415352 || rsa_pub->bitlen < 2048 ||
      rsa_pub->bitlen % 8 != 0 ||
      csp_blob_size < sizeof(PUBLICKEYSTRUC) + sizeof(RSAPUBKEY) +
                          expected_modulus) {
    LocalFree(csp_blob);
    return NRQ_CRYPTO_ERR_INVALID;
  }

  std::vector<uint8_t> exponent_be;
  DWORD exponent = rsa_pub->pubexp;
  if (exponent == 0) {
    LocalFree(csp_blob);
    return NRQ_CRYPTO_ERR_INVALID;
  }
  // Emit the exponent in big-endian without leading zero bytes.
  bool started = false;
  for (int shift = 24; shift >= 0; shift -= 8) {
    const uint8_t byte = static_cast<uint8_t>((exponent >> shift) & 0xFFu);
    if (byte != 0) started = true;
    if (started) exponent_be.push_back(byte);
  }
  if (exponent_be.empty()) {
    LocalFree(csp_blob);
    return NRQ_CRYPTO_ERR_INVALID;
  }

  std::vector<uint8_t> modulus_be(expected_modulus);
  for (DWORD i = 0; i < expected_modulus; ++i) {
    modulus_be[i] = modulus[expected_modulus - 1 - i];
  }

  BCRYPT_RSAKEY_BLOB header{};
  header.Magic = BCRYPT_RSAPUBLIC_MAGIC;
  header.BitLength = rsa_pub->bitlen;
  header.cbPublicExp = static_cast<ULONG>(exponent_be.size());
  header.cbModulus = expected_modulus;
  std::vector<uint8_t> bcrypt_blob(sizeof(header) + exponent_be.size() +
                                   modulus_be.size());
  std::memcpy(bcrypt_blob.data(), &header, sizeof(header));
  std::memcpy(bcrypt_blob.data() + sizeof(header), exponent_be.data(),
              exponent_be.size());
  std::memcpy(bcrypt_blob.data() + sizeof(header) + exponent_be.size(),
              modulus_be.data(), modulus_be.size());
  LocalFree(csp_blob);

  AlgorithmHandle rsa_alg;
  if (!nt_ok(BCryptOpenAlgorithmProvider(&rsa_alg.handle, BCRYPT_RSA_ALGORITHM,
                                         nullptr, 0))) {
    return NRQ_CRYPTO_ERR_UNSUPPORTED;
  }
  KeyHandle key;
  if (!nt_ok(BCryptImportKeyPair(
          rsa_alg.handle, nullptr, BCRYPT_RSAPUBLIC_BLOB, &key.handle,
          bcrypt_blob.data(), static_cast<ULONG>(bcrypt_blob.size()), 0))) {
    return NRQ_CRYPTO_ERR_INVALID;
  }

  uint8_t digest[32];
  const int32_t hash_status =
      sha256(data, data_len, digest);
  if (hash_status != NRQ_CRYPTO_OK) return hash_status;
  BCRYPT_PSS_PADDING_INFO padding{};
  padding.pszAlgId = BCRYPT_SHA256_ALGORITHM;
  padding.cbSalt = 32;
  const NTSTATUS valid = BCryptVerifySignature(
      key.handle, &padding, digest, sizeof(digest),
      const_cast<PUCHAR>(signature), static_cast<ULONG>(signature_len),
      BCRYPT_PAD_PSS);
  return nt_ok(valid) ? NRQ_CRYPTO_OK : NRQ_CRYPTO_ERR_VERIFY;
}

}  // namespace

const ProviderInfo& provider_info() {
  static const ProviderInfo info{
      NRQ_CRYPTO_PROVIDER_WINDOWS_CNG,
      "windows-cng",
      "bcrypt",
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
  return hash_with_algorithm(BCRYPT_SHA256_ALGORITHM, data, len, out, 32);
}

int32_t sha512(const uint8_t* data, std::size_t len, uint8_t out[64]) {
  return hash_with_algorithm(BCRYPT_SHA512_ALGORITHM, data, len, out, 64);
}

int32_t random_bytes(uint8_t* out, std::size_t len) {
  constexpr std::size_t kMaxRandomRequest = 1024u * 1024u;
  if (len > kMaxRandomRequest) return NRQ_CRYPTO_ERR_INVALID;
  if (len == 0) return NRQ_CRYPTO_OK;
  if (out == nullptr) return NRQ_CRYPTO_ERR_INVALID;
  if (len > static_cast<std::size_t>(ULONG_MAX)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  const NTSTATUS status =
      BCryptGenRandom(nullptr, out, static_cast<ULONG>(len),
                      BCRYPT_USE_SYSTEM_PREFERRED_RNG);
  if (!nt_ok(status)) return NRQ_CRYPTO_ERR_ENTROPY;
  return NRQ_CRYPTO_OK;
}

int32_t hmac_sha256(const uint8_t* key, std::size_t key_len,
                    const uint8_t* data, std::size_t data_len,
                    uint8_t out[32]) {
  return hmac_with_algorithm(BCRYPT_SHA256_ALGORITHM, key, key_len, data,
                             data_len, out, 32);
}

int32_t hmac_sha512(const uint8_t* key, std::size_t key_len,
                    const uint8_t* data, std::size_t data_len,
                    uint8_t out[64]) {
  return hmac_with_algorithm(BCRYPT_SHA512_ALGORITHM, key, key_len, data,
                             data_len, out, 64);
}

int32_t aead_aes256_gcm_seal(const uint8_t key[32], const uint8_t nonce[12],
                             const uint8_t* aad, std::size_t aad_len,
                             const uint8_t* plain, std::size_t plain_len,
                             uint8_t* cipher, std::size_t cipher_cap,
                             uint8_t tag[16]) {
  if (key == nullptr || nonce == nullptr || tag == nullptr) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  if ((plain_len != 0 && plain == nullptr) ||
      (aad_len != 0 && aad == nullptr) ||
      (plain_len != 0 && cipher == nullptr)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  if (cipher_cap < plain_len) return NRQ_CRYPTO_ERR_BUFFER;
  if (plain_len > static_cast<std::size_t>(ULONG_MAX) ||
      aad_len > static_cast<std::size_t>(ULONG_MAX) ||
      cipher_cap > static_cast<std::size_t>(ULONG_MAX)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  AlgorithmHandle alg;
  if (!nt_ok(BCryptOpenAlgorithmProvider(&alg.handle, BCRYPT_AES_ALGORITHM,
                                         nullptr, 0))) {
    return NRQ_CRYPTO_ERR_PROVIDER;
  }
  if (!nt_ok(BCryptSetProperty(
          alg.handle, BCRYPT_CHAINING_MODE,
          reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_GCM)),
          sizeof(BCRYPT_CHAIN_MODE_GCM), 0))) {
    return NRQ_CRYPTO_ERR_UNSUPPORTED;
  }
  KeyHandle key_handle;
  if (!nt_ok(BCryptGenerateSymmetricKey(
          alg.handle, &key_handle.handle, nullptr, 0,
          const_cast<PUCHAR>(key), 32, 0))) {
    return NRQ_CRYPTO_ERR_PROVIDER;
  }
  BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO auth{};
  BCRYPT_INIT_AUTH_MODE_INFO(auth);
  auth.pbNonce = const_cast<PUCHAR>(nonce);
  auth.cbNonce = 12;
  auth.pbAuthData = aad_len != 0 ? const_cast<PUCHAR>(aad) : nullptr;
  auth.cbAuthData = static_cast<ULONG>(aad_len);
  auth.pbTag = tag;
  auth.cbTag = 16;
  ULONG produced = 0;
  const NTSTATUS status = BCryptEncrypt(
      key_handle.handle, const_cast<PUCHAR>(plain),
      static_cast<ULONG>(plain_len), &auth, nullptr, 0, cipher,
      static_cast<ULONG>(cipher_cap), &produced, 0);
  if (!nt_ok(status)) return NRQ_CRYPTO_ERR_PROVIDER;
  if (produced != plain_len) return NRQ_CRYPTO_ERR_PROVIDER;
  return NRQ_CRYPTO_OK;
}

int32_t aead_aes256_gcm_open(const uint8_t key[32], const uint8_t nonce[12],
                             const uint8_t* aad, std::size_t aad_len,
                             const uint8_t* cipher, std::size_t cipher_len,
                             const uint8_t tag[16], uint8_t* plain,
                             std::size_t plain_cap, std::size_t* out_plain_len) {
  if (key == nullptr || nonce == nullptr || tag == nullptr ||
      out_plain_len == nullptr) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  *out_plain_len = 0;
  if ((cipher_len != 0 && cipher == nullptr) ||
      (aad_len != 0 && aad == nullptr) ||
      (cipher_len != 0 && plain == nullptr)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  if (plain_cap < cipher_len) return NRQ_CRYPTO_ERR_BUFFER;
  if (cipher_len > static_cast<std::size_t>(ULONG_MAX) ||
      aad_len > static_cast<std::size_t>(ULONG_MAX) ||
      plain_cap > static_cast<std::size_t>(ULONG_MAX)) {
    return NRQ_CRYPTO_ERR_INVALID;
  }
  AlgorithmHandle alg;
  if (!nt_ok(BCryptOpenAlgorithmProvider(&alg.handle, BCRYPT_AES_ALGORITHM,
                                         nullptr, 0))) {
    return NRQ_CRYPTO_ERR_PROVIDER;
  }
  if (!nt_ok(BCryptSetProperty(
          alg.handle, BCRYPT_CHAINING_MODE,
          reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_GCM)),
          sizeof(BCRYPT_CHAIN_MODE_GCM), 0))) {
    return NRQ_CRYPTO_ERR_UNSUPPORTED;
  }
  KeyHandle key_handle;
  if (!nt_ok(BCryptGenerateSymmetricKey(
          alg.handle, &key_handle.handle, nullptr, 0,
          const_cast<PUCHAR>(key), 32, 0))) {
    return NRQ_CRYPTO_ERR_PROVIDER;
  }
  BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO auth{};
  BCRYPT_INIT_AUTH_MODE_INFO(auth);
  auth.pbNonce = const_cast<PUCHAR>(nonce);
  auth.cbNonce = 12;
  auth.pbAuthData = aad_len != 0 ? const_cast<PUCHAR>(aad) : nullptr;
  auth.cbAuthData = static_cast<ULONG>(aad_len);
  auth.pbTag = const_cast<PUCHAR>(tag);
  auth.cbTag = 16;

  std::vector<uint8_t> temporary(cipher_len);
  ULONG produced = 0;
  const NTSTATUS status = BCryptDecrypt(
      key_handle.handle, const_cast<PUCHAR>(cipher),
      static_cast<ULONG>(cipher_len), &auth, nullptr, 0,
      temporary.empty() ? nullptr : temporary.data(),
      static_cast<ULONG>(temporary.size()), &produced, 0);
  if (!nt_ok(status)) {
    if (status == static_cast<NTSTATUS>(0xC000A002u)) {
      return NRQ_CRYPTO_ERR_AUTH;
    }
    return NRQ_CRYPTO_ERR_PROVIDER;
  }
  if (produced != cipher_len) return NRQ_CRYPTO_ERR_PROVIDER;
  if (!temporary.empty()) {
    std::memcpy(plain, temporary.data(), temporary.size());
  }
  *out_plain_len = cipher_len;
  return NRQ_CRYPTO_OK;
}

int32_t verify_certificate(const char* chain_pem, std::size_t chain_len,
                           const char* roots_pem, std::size_t roots_len,
                           const char* hostname) {
  return verify_certificate_impl(chain_pem, chain_len, roots_pem, roots_len,
                                 hostname);
}

int32_t verify_rsa_pss_sha256(const uint8_t* spki_der, std::size_t spki_len,
                              const uint8_t* data, std::size_t data_len,
                              const uint8_t* signature,
                              std::size_t signature_len) {
  return verify_rsa_pss_impl(spki_der, spki_len, data, data_len, signature,
                             signature_len);
}

}  // namespace nirq::crypto
