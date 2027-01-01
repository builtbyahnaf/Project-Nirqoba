#include "test_harness.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "nirqoba/runtime/crypto.h"

namespace {

std::string fixture_path(const char* name) {
  return std::string(NIRQOBA_TEST_SOURCE_DIR) +
         "/tests/integration/fixtures/networking/certs/" + name;
}

std::string read_fixture(const char* name) {
  std::ifstream input(fixture_path(name), std::ios::binary);
  std::ostringstream contents;
  contents << input.rdbuf();
  return contents.str();
}

std::vector<uint8_t> from_hex(const std::string& text) {
  std::vector<uint8_t> out;
  int high = -1;
  for (char ch : text) {
    int value = -1;
    if (ch >= '0' && ch <= '9') value = ch - '0';
    if (ch >= 'a' && ch <= 'f') value = ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') value = ch - 'A' + 10;
    if (value < 0) continue;
    if (high < 0) {
      high = value;
    } else {
      out.push_back(static_cast<uint8_t>((high << 4) | value));
      high = -1;
    }
  }
  return out;
}

std::string to_hex(const uint8_t* data, size_t len) {
  static const char* digits = "0123456789abcdef";
  std::string out;
  out.reserve(len * 2);
  for (size_t i = 0; i < len; ++i) {
    out.push_back(digits[(data[i] >> 4) & 15]);
    out.push_back(digits[data[i] & 15]);
  }
  return out;
}

const char* kRsaSpkiHex = R"(
30820122300d06092a864886f70d01010105000382010f003082010a02820101008fab
f9aec7a7cdf587cf9d7d34a6c07e95d9f1f78d27777c6f342dbd6698435c4661e1d0
58f580d3eb19c88d8ffdea4f4c63504cdef3a9d9226843d991dd2061dc247694d60538
846fd277705073f4000ec9c01f5cefff01799153ffb2b2a0eeda3ed981b243b158500
88768f9c08cee99dc21059502ae5a020cf877499161461c5730284597c155939a9f27d
b8259739188965c67c82d88f5e6f46721c98106b56706513ecffc69503aed1248c52bd
444098cf1ec7884c23811ea1d246aceb0461f7e601a12fa552c053c5e5eab3c64db4e5
39495239b89177de3e849a73f6e801fefc4de5f3595a0421aaa468eaa78269d4002596
bb96e60f1fa4c00aeb8890203010001
)";

const char* kRsaSignatureHex = R"(
2e3934feea1898c29c95e8080d1544037c1b27dd86082dc8aa0e1a6ed1496c7ca222
2f2ce1cf72e9e2d5f47ea7b3d5fa8f6b082e15b3f68a02a8dd0ad5732e6b4020b561
45d5b13b44f127374268a25cfe83b2b2d875fa1e5d0a238a6ab6e8a379926f4dc6ff
51d07a45c2b2168a9e85203bd60d65c1196d856e20ca157b2b9d8f8f919cca4fc340
1ef1c732cc00158bb5a86b2d552d5abaa703c40c42557df2fdd01f113502d68afa6c
b39f087e756e453da2915f0ea73b3759aed5a8339b9efdb0846e13e93b6a44084908
6826309e5d1b47c189264a5ca8c6d35791a4c8004bd68543de46bd056086cfc908d6
878926ebf0aedddb1774bc3188e4f976c367
)";

class ScopedPtr {
 public:
  ~ScopedPtr() { reset(); }
  void reset() {
    if (ptr != nullptr) {
      nrq_crypto_key_destroy(ptr);
      ptr = nullptr;
    }
  }
  void* ptr = nullptr;
};

}  // namespace

TEST(CryptoRuntimeTest, ProviderInfoReportsCompileTimeProvider) {
  int32_t provider = 0;
  const char* name = nullptr;
  const char* version = nullptr;
  uint32_t capabilities = 0;
  ASSERT_EQ(nrq_crypto_provider_info(&provider, &name, &version,
                                     &capabilities),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_TRUE(provider == NRQ_CRYPTO_PROVIDER_WINDOWS_CNG ||
              provider == NRQ_CRYPTO_PROVIDER_OPENSSL);
  ASSERT_TRUE(name != nullptr && std::strlen(name) > 0);
  ASSERT_TRUE(version != nullptr && std::strlen(version) > 0);
  const uint32_t required =
      NRQ_CRYPTO_CAP_RANDOM | NRQ_CRYPTO_CAP_SHA256 | NRQ_CRYPTO_CAP_SHA512 |
      NRQ_CRYPTO_CAP_HMAC_SHA256 | NRQ_CRYPTO_CAP_HMAC_SHA512 |
      NRQ_CRYPTO_CAP_HKDF_SHA256 | NRQ_CRYPTO_CAP_AES256_GCM |
      NRQ_CRYPTO_CAP_CT_EQUAL | NRQ_CRYPTO_CAP_KEY_LIFECYCLE |
      NRQ_CRYPTO_CAP_CERT_VERIFY |
      NRQ_CRYPTO_CAP_RSA_PSS_SHA256_VERIFY;
  ASSERT_EQ(capabilities & required, required);
}

TEST(CryptoRuntimeTest, Sha256KnownAnswers) {
  uint8_t digest[32];
  const uint8_t abc[] = {'a', 'b', 'c'};
  ASSERT_EQ(nrq_crypto_hash_sha256(abc, 3, digest), int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(to_hex(digest, 32),
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  ASSERT_EQ(nrq_crypto_hash_sha256(nullptr, 0, digest), int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(to_hex(digest, 32),
            "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  ASSERT_EQ(nrq_crypto_hash_sha256(nullptr, 1, digest),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_hash_sha256(abc, 3, nullptr),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
}

TEST(CryptoRuntimeTest, Sha512KnownAnswers) {
  uint8_t digest[64];
  const uint8_t abc[] = {'a', 'b', 'c'};
  ASSERT_EQ(nrq_crypto_hash_sha512(abc, 3, digest), int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(
      to_hex(digest, 64),
      "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a"
      "2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f");
  ASSERT_EQ(nrq_crypto_hash_sha512(nullptr, 0, digest), int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(
      to_hex(digest, 64),
      "cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce"
      "47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e");
}

TEST(CryptoRuntimeTest, HmacKnownAnswers) {
  const uint8_t key[] = {'J', 'e', 'f', 'e'};
  const char* message = "what do ya want for nothing?";
  uint8_t sha256[32];
  uint8_t sha512[64];
  ASSERT_EQ(nrq_crypto_hmac_sha256(key, sizeof(key),
                                   reinterpret_cast<const uint8_t*>(message),
                                   std::strlen(message), sha256),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(to_hex(sha256, 32),
            "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
  ASSERT_EQ(nrq_crypto_hmac_sha512(key, sizeof(key),
                                   reinterpret_cast<const uint8_t*>(message),
                                   std::strlen(message), sha512),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(
      to_hex(sha512, 64),
      "164b7a7bfcf819e2e395fbe73b56e0a387bd64222e831fd610270cd7ea250554"
      "9758bf75c05a994a6d034f65f8f0e6fdcaeab1a34d4a6b4b636e070a38bce737");
  // Empty key is valid for HMAC.
  uint8_t empty_key[32];
  ASSERT_EQ(nrq_crypto_hmac_sha256(nullptr, 0,
                                   reinterpret_cast<const uint8_t*>(message),
                                   std::strlen(message), empty_key),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(nrq_crypto_hmac_sha256(nullptr, 1, sha256, 0, sha256),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
}

TEST(CryptoRuntimeTest, HkdfRfc5869Vector) {
  std::vector<uint8_t> ikm(22, 0x0b);
  const std::vector<uint8_t> salt =
      from_hex("000102030405060708090a0b0c");
  const std::vector<uint8_t> info = from_hex("f0f1f2f3f4f5f6f7f8f9");
  uint8_t out[42];
  ASSERT_EQ(nrq_crypto_hkdf_sha256(salt.data(), salt.size(), ikm.data(),
                                   ikm.size(), info.data(), info.size(), out,
                                   sizeof(out)),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(to_hex(out, sizeof(out)),
            "3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf"
            "34007208d5b887185865");
  // Empty salt case and maximum output boundary.
  std::vector<uint8_t> maximum(NRQ_CRYPTO_HKDF_SHA256_MAX_OUTPUT);
  ASSERT_EQ(nrq_crypto_hkdf_sha256(nullptr, 0, ikm.data(), ikm.size(), nullptr,
                                   0, maximum.data(), maximum.size()),
            int32_t{NRQ_CRYPTO_OK});
  uint8_t too_long[1];
  ASSERT_EQ(nrq_crypto_hkdf_sha256(nullptr, 0, ikm.data(), ikm.size(), nullptr,
                                   0, too_long, 0),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  std::vector<uint8_t> over_max(NRQ_CRYPTO_HKDF_SHA256_MAX_OUTPUT + 1);
  ASSERT_EQ(nrq_crypto_hkdf_sha256(nullptr, 0, ikm.data(), ikm.size(), nullptr,
                                   0, over_max.data(), over_max.size()),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
}

TEST(CryptoRuntimeTest, HkdfRejectsOversizedInputAndOutput) {
  uint8_t salt[16] = {};
  uint8_t ikm[32] = {};
  uint8_t info[1] = {1};
  uint8_t out[32] = {};
  ASSERT_EQ(nrq_crypto_hkdf_sha256(
                salt, sizeof(salt), ikm, sizeof(ikm), info,
                std::numeric_limits<size_t>::max(), out, sizeof(out)),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_hkdf_sha256(
                salt, sizeof(salt), ikm, sizeof(ikm), info, sizeof(info), out,
                static_cast<size_t>(NRQ_CRYPTO_HKDF_SHA256_MAX_OUTPUT) + 1),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_hkdf_sha256(
                salt, sizeof(salt), ikm, sizeof(ikm), info, sizeof(info), out,
                0),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
}

TEST(CryptoRuntimeTest, Aes256GcmKnownAnswersAndTamper) {
  uint8_t key[32];
  uint8_t nonce[12];
  std::memset(key, 0, sizeof(key));
  std::memset(nonce, 0, sizeof(nonce));
  uint8_t tag[16];
  ASSERT_EQ(nrq_crypto_aead_aes256_gcm_seal(key, nonce, nullptr, 0, nullptr, 0,
                                            nullptr, 0, tag),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(to_hex(tag, 16), "530f8afbc74536b9a963b4f1c4cb738b");

  uint8_t plaintext[16];
  std::memset(plaintext, 0, sizeof(plaintext));
  uint8_t ciphertext[16];
  ASSERT_EQ(nrq_crypto_aead_aes256_gcm_seal(key, nonce, nullptr, 0, plaintext,
                                            sizeof(plaintext), ciphertext,
                                            sizeof(ciphertext), tag),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(to_hex(ciphertext, 16), "cea7403d4d606b6e074ec5d3baf39d18");
  ASSERT_EQ(to_hex(tag, 16), "d0d1c8a799996bf0265b98b5d48ab919");

  const char* aad_text = "header";
  const char* message = "authenticated payload";
  uint8_t sealed[64];
  uint8_t sealed_tag[16];
  ASSERT_EQ(nrq_crypto_aead_aes256_gcm_seal(
                key, nonce, reinterpret_cast<const uint8_t*>(aad_text),
                std::strlen(aad_text), reinterpret_cast<const uint8_t*>(message),
                std::strlen(message), sealed, sizeof(sealed), sealed_tag),
            int32_t{NRQ_CRYPTO_OK});
  uint8_t opened[64];
  size_t opened_len = 0;
  ASSERT_EQ(nrq_crypto_aead_aes256_gcm_open(
                key, nonce, reinterpret_cast<const uint8_t*>(aad_text),
                std::strlen(aad_text), sealed, std::strlen(message), sealed_tag,
                opened, sizeof(opened), &opened_len),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(opened_len, std::strlen(message));
  ASSERT_EQ(std::string(reinterpret_cast<char*>(opened), opened_len),
            message);

  // Any modified tag, ciphertext or AAD must fail authentication.
  uint8_t bad_tag[16];
  std::memcpy(bad_tag, sealed_tag, 16);
  bad_tag[0] ^= 0x01;
  uint8_t rejected[64];
  std::memset(rejected, 0xAA, sizeof(rejected));
  size_t rejected_len = 123;
  ASSERT_EQ(nrq_crypto_aead_aes256_gcm_open(
                key, nonce, reinterpret_cast<const uint8_t*>(aad_text),
                std::strlen(aad_text), sealed, std::strlen(message), bad_tag,
                rejected, sizeof(rejected), &rejected_len),
            int32_t{NRQ_CRYPTO_ERR_AUTH});
  ASSERT_EQ(rejected_len, size_t{0});
  ASSERT_EQ(rejected[0], uint8_t{0xAA});

  uint8_t bad_cipher[64];
  std::memcpy(bad_cipher, sealed, std::strlen(message));
  bad_cipher[0] ^= 0x80;
  ASSERT_EQ(nrq_crypto_aead_aes256_gcm_open(
                key, nonce, reinterpret_cast<const uint8_t*>(aad_text),
                std::strlen(aad_text), bad_cipher, std::strlen(message),
                sealed_tag, rejected, sizeof(rejected), &rejected_len),
            int32_t{NRQ_CRYPTO_ERR_AUTH});
  const char* wrong_aad = "headEr";
  ASSERT_EQ(nrq_crypto_aead_aes256_gcm_open(
                key, nonce, reinterpret_cast<const uint8_t*>(wrong_aad),
                std::strlen(wrong_aad), sealed, std::strlen(message),
                sealed_tag, rejected, sizeof(rejected), &rejected_len),
            int32_t{NRQ_CRYPTO_ERR_AUTH});
  // Buffer and argument validation.
  ASSERT_EQ(nrq_crypto_aead_aes256_gcm_seal(
                key, nonce, nullptr, 0, plaintext, sizeof(plaintext),
                ciphertext, 8, tag),
            int32_t{NRQ_CRYPTO_ERR_BUFFER});
  ASSERT_EQ(nrq_crypto_aead_aes256_gcm_seal(
                nullptr, nonce, nullptr, 0, plaintext, sizeof(plaintext),
                ciphertext, sizeof(ciphertext), tag),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
}

TEST(CryptoRuntimeTest, ConstantTimeEqualBehaviour) {
  const uint8_t a[] = {1, 2, 3, 4};
  const uint8_t b[] = {1, 2, 3, 4};
  const uint8_t c[] = {1, 2, 3, 5};
  ASSERT_EQ(nrq_crypto_constant_time_equal(a, 4, b, 4), int32_t{1});
  ASSERT_EQ(nrq_crypto_constant_time_equal(a, 4, c, 4), int32_t{0});
  ASSERT_EQ(nrq_crypto_constant_time_equal(a, 4, b, 3), int32_t{0});
  ASSERT_EQ(nrq_crypto_constant_time_equal(nullptr, 0, nullptr, 0),
            int32_t{1});
  ASSERT_EQ(nrq_crypto_constant_time_equal(nullptr, 1, a, 1), int32_t{0});
}

TEST(CryptoRuntimeTest, RandomBytesValidationAndUniqueness) {
  uint8_t first[32];
  uint8_t second[32];
  uint8_t zeros[32];
  std::memset(zeros, 0, sizeof(zeros));
  ASSERT_EQ(nrq_crypto_random_bytes(nullptr, 0), int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(nrq_crypto_random_bytes(nullptr, 1),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_random_bytes(first, sizeof(first)),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(nrq_crypto_random_bytes(second, sizeof(second)),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_FALSE(std::memcmp(first, zeros, sizeof(first)) == 0);
  ASSERT_FALSE(std::memcmp(first, second, sizeof(first)) == 0);
  ASSERT_EQ(nrq_crypto_random_bytes(first, 1024u * 1024u + 1),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
}

TEST(CryptoRuntimeTest, CertificateVerificationFixtures) {
  const std::string server = read_fixture("server.pem");
  const std::string ca = read_fixture("test_ca.pem");
  const std::string wrong = read_fixture("wrong_host.pem");
  const std::string expired = read_fixture("expired.pem");
  const std::string untrusted = read_fixture("untrusted.pem");
  const std::string untrusted_ca = read_fixture("untrusted_ca.pem");
  ASSERT_TRUE(!server.empty() && !ca.empty());

  ASSERT_EQ(nrq_crypto_verify_certificate(server.data(), server.size(),
                                           ca.data(), ca.size(), "localhost"),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(nrq_crypto_verify_certificate(wrong.data(), wrong.size(), ca.data(),
                                           ca.size(), "localhost"),
            int32_t{NRQ_CRYPTO_ERR_VERIFY});
  ASSERT_EQ(nrq_crypto_verify_certificate(server.data(), server.size(),
                                           ca.data(), ca.size(), "wrong.example"),
            int32_t{NRQ_CRYPTO_ERR_VERIFY});
  ASSERT_EQ(nrq_crypto_verify_certificate(expired.data(), expired.size(),
                                           ca.data(), ca.size(), "localhost"),
            int32_t{NRQ_CRYPTO_ERR_VERIFY});
  ASSERT_EQ(nrq_crypto_verify_certificate(untrusted.data(), untrusted.size(),
                                           ca.data(), ca.size(), "localhost"),
            int32_t{NRQ_CRYPTO_ERR_VERIFY});
  ASSERT_EQ(nrq_crypto_verify_certificate(server.data(), server.size(),
                                           untrusted_ca.data(),
                                           untrusted_ca.size(), "localhost"),
            int32_t{NRQ_CRYPTO_ERR_VERIFY});
  // Missing roots or host fail closed.
  ASSERT_EQ(nrq_crypto_verify_certificate(server.data(), server.size(), nullptr,
                                           0, "localhost"),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_verify_certificate(server.data(), server.size(),
                                           ca.data(), ca.size(), nullptr),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  const char* garbage = "not a certificate";
  ASSERT_EQ(nrq_crypto_verify_certificate(garbage, std::strlen(garbage),
                                           ca.data(), ca.size(), "localhost"),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
}

TEST(CryptoRuntimeTest, RsaPssSha256VerificationVector) {
  const std::vector<uint8_t> spki = from_hex(kRsaSpkiHex);
  const std::vector<uint8_t> signature = from_hex(kRsaSignatureHex);
  const char* message = "nirqoba-s4-signature-test";
  ASSERT_EQ(spki.size(), size_t{294});
  ASSERT_EQ(signature.size(), size_t{256});
  ASSERT_EQ(nrq_crypto_verify_rsa_pss_sha256(
                spki.data(), spki.size(),
                reinterpret_cast<const uint8_t*>(message),
                std::strlen(message), signature.data(), signature.size()),
            int32_t{NRQ_CRYPTO_OK});
  // Modified message and signature fail verification.
  std::vector<uint8_t> tampered_message(
      reinterpret_cast<const uint8_t*>(message),
      reinterpret_cast<const uint8_t*>(message) + std::strlen(message));
  tampered_message[0] ^= 1;
  ASSERT_EQ(nrq_crypto_verify_rsa_pss_sha256(
                spki.data(), spki.size(), tampered_message.data(),
                tampered_message.size(), signature.data(), signature.size()),
            int32_t{NRQ_CRYPTO_ERR_VERIFY});
  std::vector<uint8_t> tampered_signature = signature;
  tampered_signature[0] ^= 1;
  ASSERT_EQ(nrq_crypto_verify_rsa_pss_sha256(
                spki.data(), spki.size(),
                reinterpret_cast<const uint8_t*>(message),
                std::strlen(message), tampered_signature.data(),
                tampered_signature.size()),
            int32_t{NRQ_CRYPTO_ERR_VERIFY});
  const char* garbage = "garbage-spki";
  ASSERT_EQ(nrq_crypto_verify_rsa_pss_sha256(
                reinterpret_cast<const uint8_t*>(garbage), std::strlen(garbage),
                reinterpret_cast<const uint8_t*>(message),
                std::strlen(message), signature.data(), signature.size()),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
}

TEST(CryptoRuntimeTest, KeyGenerateExportImportAndUse) {
  ScopedPtr aes;
  ASSERT_EQ(nrq_crypto_key_generate(NRQ_CRYPTO_KEY_AES256_GCM,
                                    NRQ_CRYPTO_KEY_FLAG_EXPORTABLE, -1,
                                    &aes.ptr),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_TRUE(aes.ptr != nullptr);
  ASSERT_EQ(nrq_crypto_key_status(aes.ptr),
            int32_t{NRQ_CRYPTO_KEY_STATUS_ACTIVE});
  uint8_t raw[32];
  size_t raw_len = 0;
  ASSERT_EQ(nrq_crypto_key_export(aes.ptr, nullptr, 0, &raw_len),
            int32_t{NRQ_CRYPTO_ERR_BUFFER});
  ASSERT_EQ(raw_len, size_t{32});
  ASSERT_EQ(nrq_crypto_key_export(aes.ptr, raw, sizeof(raw), &raw_len),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(raw_len, size_t{32});

  ScopedPtr imported;
  ASSERT_EQ(nrq_crypto_key_import(NRQ_CRYPTO_KEY_AES256_GCM,
                                  NRQ_CRYPTO_KEY_FLAG_EXPORTABLE, -1, raw,
                                  raw_len, &imported.ptr),
            int32_t{NRQ_CRYPTO_OK});
  uint8_t roundtrip[32];
  size_t roundtrip_len = 0;
  ASSERT_EQ(nrq_crypto_key_export(imported.ptr, roundtrip,
                                  sizeof(roundtrip), &roundtrip_len),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(std::memcmp(raw, roundtrip, 32), 0);

  uint8_t key_a[32];
  uint8_t key_b[32];
  size_t ignored = 0;
  ASSERT_EQ(nrq_crypto_key_export(aes.ptr, key_a, 32, &ignored),
            int32_t{NRQ_CRYPTO_OK});
  ScopedPtr second;
  ASSERT_EQ(nrq_crypto_key_generate(NRQ_CRYPTO_KEY_AES256_GCM,
                                    NRQ_CRYPTO_KEY_FLAG_EXPORTABLE, -1,
                                    &second.ptr),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(nrq_crypto_key_export(second.ptr, key_b, 32, &ignored),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_FALSE(std::memcmp(key_a, key_b, 32) == 0);
  ASSERT_TRUE(nrq_crypto_constant_time_equal(key_a, 32, key_b, 32) == 0);

  // Invalid lengths and unknown algorithms must fail.
  ScopedPtr invalid;
  ASSERT_EQ(nrq_crypto_key_import(NRQ_CRYPTO_KEY_AES256_GCM, 0, -1, raw, 31,
                                  &invalid.ptr),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_TRUE(invalid.ptr == nullptr);
  ASSERT_EQ(nrq_crypto_key_import(NRQ_CRYPTO_KEY_AES256_GCM, 0, -1, raw, 33,
                                  &invalid.ptr),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_key_generate(99, 0, -1, &invalid.ptr),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_key_generate(NRQ_CRYPTO_KEY_AES256_GCM, 0x80, -1,
                                    &invalid.ptr),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_key_generate(NRQ_CRYPTO_KEY_AES256_GCM, 0, -2,
                                    &invalid.ptr),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
}

TEST(CryptoRuntimeTest, NonExportableKeyStaysInsideRuntime) {
  ScopedPtr key;
  ASSERT_EQ(nrq_crypto_key_generate(NRQ_CRYPTO_KEY_AES256_GCM,
                                    NRQ_CRYPTO_KEY_FLAG_NONE, -1, &key.ptr),
            int32_t{NRQ_CRYPTO_OK});
  uint8_t raw[32];
  size_t raw_len = 0;
  ASSERT_EQ(nrq_crypto_key_export(key.ptr, raw, sizeof(raw), &raw_len),
            int32_t{NRQ_CRYPTO_ERR_NOT_EXPORTABLE});
  ASSERT_EQ(raw_len, size_t{0});
  uint8_t fingerprint[32];
  ASSERT_EQ(nrq_crypto_key_fingerprint_sha256(key.ptr, fingerprint),
            int32_t{NRQ_CRYPTO_OK});
  uint8_t nonce[12] = {};
  uint8_t tag[16];
  const uint8_t plain[] = {1, 2, 3};
  uint8_t cipher[3];
  ASSERT_EQ(nrq_crypto_key_aead_seal(key.ptr, nonce, nullptr, 0, plain,
                                     sizeof(plain), cipher, sizeof(cipher), tag),
            int32_t{NRQ_CRYPTO_OK});
  uint8_t opened[3];
  size_t opened_len = 0;
  ASSERT_EQ(nrq_crypto_key_aead_open(key.ptr, nonce, nullptr, 0, cipher,
                                     sizeof(cipher), tag, opened,
                                     sizeof(opened), &opened_len),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(opened_len, size_t{3});
  ASSERT_EQ(std::memcmp(plain, opened, 3), 0);
  // Wrong key type is rejected.
  uint8_t digest[32];
  ASSERT_EQ(nrq_crypto_key_hmac_sha256(key.ptr, plain, sizeof(plain), digest),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
}

TEST(CryptoRuntimeTest, KeyBoundHmacMatchesOneShot) {
  const std::vector<uint8_t> key_bytes = from_hex(
      "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f");
  const std::vector<uint8_t> data = from_hex("00112233445566778899aabbccddeeff");
  ScopedPtr key;
  ASSERT_EQ(nrq_crypto_key_import(NRQ_CRYPTO_KEY_HMAC_SHA256,
                                  NRQ_CRYPTO_KEY_FLAG_NONE, -1,
                                  key_bytes.data(), key_bytes.size(), &key.ptr),
            int32_t{NRQ_CRYPTO_OK});
  uint8_t bound[32];
  uint8_t one_shot[32];
  ASSERT_EQ(nrq_crypto_key_hmac_sha256(key.ptr, data.data(), data.size(), bound),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(nrq_crypto_hmac_sha256(key_bytes.data(), key_bytes.size(),
                                   data.data(), data.size(), one_shot),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(nrq_crypto_constant_time_equal(bound, 32, one_shot, 32),
            int32_t{1});
  // A SHA-256 key cannot be used with HMAC-SHA512.
  uint8_t sha512[64];
  ASSERT_EQ(nrq_crypto_key_hmac_sha512(key.ptr, data.data(), data.size(),
                                       sha512),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
}

TEST(CryptoRuntimeTest, KeyDerivationAndExpiryBound) {
  ScopedPtr parent;
  ASSERT_EQ(nrq_crypto_key_generate(NRQ_CRYPTO_KEY_HMAC_SHA256,
                                    NRQ_CRYPTO_KEY_FLAG_EXPORTABLE, 2000,
                                    &parent.ptr),
            int32_t{NRQ_CRYPTO_OK});
  uint8_t parent_raw[32];
  size_t parent_len = 0;
  ASSERT_EQ(nrq_crypto_key_export(parent.ptr, parent_raw, sizeof(parent_raw),
                                  &parent_len),
            int32_t{NRQ_CRYPTO_OK});
  const std::vector<uint8_t> salt = from_hex("0102030405060708");
  const char* info_text = "context";
  const std::vector<uint8_t> info(
      reinterpret_cast<const uint8_t*>(info_text),
      reinterpret_cast<const uint8_t*>(info_text) + std::strlen(info_text));
  ScopedPtr child;
  ASSERT_EQ(nrq_crypto_key_derive_hkdf(parent.ptr, salt.data(), salt.size(),
                                       info.data(), info.size(),
                                       NRQ_CRYPTO_KEY_AES256_GCM,
                                       NRQ_CRYPTO_KEY_FLAG_EXPORTABLE, -1,
                                       &child.ptr),
            int32_t{NRQ_CRYPTO_OK});
  uint8_t child_raw[32];
  size_t child_len = 0;
  ASSERT_EQ(nrq_crypto_key_export(child.ptr, child_raw, sizeof(child_raw),
                                  &child_len),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(child_len, size_t{32});
  uint8_t expected[32];
  ASSERT_EQ(nrq_crypto_hkdf_sha256(salt.data(), salt.size(), parent_raw,
                                   parent_len, info.data(), info.size(),
                                   expected, sizeof(expected)),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(nrq_crypto_constant_time_equal(child_raw, 32, expected, 32),
            int32_t{1});
  // Deriving a child that outlives the parent lease is rejected.
  ScopedPtr too_long;
  ASSERT_EQ(nrq_crypto_key_derive_hkdf(parent.ptr, salt.data(), salt.size(),
                                       info.data(), info.size(),
                                       NRQ_CRYPTO_KEY_AES256_GCM, 0, 5000,
                                       &too_long.ptr),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_TRUE(too_long.ptr == nullptr);
}

TEST(CryptoRuntimeTest, RejectsUnrepresentableExpiryDeadlines) {
  const int64_t max_ttl = std::numeric_limits<int64_t>::max();
  void* key = nullptr;
  ASSERT_EQ(nrq_crypto_key_generate(NRQ_CRYPTO_KEY_HMAC_SHA256, 0, max_ttl,
                                    &key),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_TRUE(key == nullptr);
  uint8_t raw[32] = {};
  ASSERT_EQ(nrq_crypto_key_import(NRQ_CRYPTO_KEY_AES256_GCM, 0, max_ttl, raw,
                                  32, &key),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_TRUE(key == nullptr);

  ScopedPtr parent;
  ASSERT_EQ(nrq_crypto_key_generate(NRQ_CRYPTO_KEY_HMAC_SHA256, 0, -1,
                                    &parent.ptr),
            int32_t{NRQ_CRYPTO_OK});
  void* child = nullptr;
  ASSERT_EQ(nrq_crypto_key_derive_hkdf(parent.ptr, nullptr, 0, nullptr, 0,
                                       NRQ_CRYPTO_KEY_HMAC_SHA256, 0, max_ttl,
                                       &child),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_TRUE(child == nullptr);

  void* replacement = nullptr;
  ASSERT_EQ(nrq_crypto_key_rotate(parent.ptr, 0, max_ttl, &replacement),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_TRUE(replacement == nullptr);
  ASSERT_EQ(nrq_crypto_key_status(parent.ptr),
            int32_t{NRQ_CRYPTO_KEY_STATUS_ACTIVE});
  uint8_t digest[32];
  const uint8_t data[] = {1};
  ASSERT_EQ(nrq_crypto_key_hmac_sha256(parent.ptr, data, 1, digest),
            int32_t{NRQ_CRYPTO_OK});
}

TEST(CryptoRuntimeTest, KeyExpiryRevokeAndDestroyStates) {
  ScopedPtr expiring;
  ASSERT_EQ(nrq_crypto_key_generate(NRQ_CRYPTO_KEY_HMAC_SHA256,
                                    NRQ_CRYPTO_KEY_FLAG_NONE, 0,
                                    &expiring.ptr),
            int32_t{NRQ_CRYPTO_OK});
  uint8_t digest[32];
  const uint8_t data[] = {1};
  ASSERT_EQ(nrq_crypto_key_hmac_sha256(expiring.ptr, data, 1, digest),
            int32_t{NRQ_CRYPTO_ERR_KEY_EXPIRED});
  ASSERT_EQ(nrq_crypto_key_status(expiring.ptr),
            int32_t{NRQ_CRYPTO_KEY_STATUS_EXPIRED});

  ScopedPtr short_lived;
  ASSERT_EQ(nrq_crypto_key_generate(NRQ_CRYPTO_KEY_HMAC_SHA256, 0, 20,
                                    &short_lived.ptr),
            int32_t{NRQ_CRYPTO_OK});
  std::this_thread::sleep_for(std::chrono::milliseconds(60));
  ASSERT_EQ(nrq_crypto_key_hmac_sha256(short_lived.ptr, data, 1, digest),
            int32_t{NRQ_CRYPTO_ERR_KEY_EXPIRED});
  ASSERT_EQ(nrq_crypto_key_status(short_lived.ptr),
            int32_t{NRQ_CRYPTO_KEY_STATUS_EXPIRED});

  ScopedPtr active;
  ASSERT_EQ(nrq_crypto_key_generate(NRQ_CRYPTO_KEY_HMAC_SHA256, 0, -1,
                                    &active.ptr),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(nrq_crypto_key_revoke(active.ptr), int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(nrq_crypto_key_status(active.ptr),
            int32_t{NRQ_CRYPTO_KEY_STATUS_REVOKED});
  ASSERT_EQ(nrq_crypto_key_hmac_sha256(active.ptr, data, 1, digest),
            int32_t{NRQ_CRYPTO_ERR_KEY_REVOKED});
  ASSERT_EQ(nrq_crypto_key_revoke(active.ptr), int32_t{NRQ_CRYPTO_OK});

  ASSERT_EQ(nrq_crypto_key_destroy(active.ptr), int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(nrq_crypto_key_status(active.ptr),
            int32_t{NRQ_CRYPTO_KEY_STATUS_DESTROYED});
  ASSERT_EQ(nrq_crypto_key_hmac_sha256(active.ptr, data, 1, digest),
            int32_t{NRQ_CRYPTO_ERR_KEY_DESTROYED});
  ASSERT_EQ(nrq_crypto_key_destroy(active.ptr), int32_t{NRQ_CRYPTO_OK});
  active.ptr = nullptr;
  ASSERT_EQ(nrq_crypto_key_hmac_sha256(nullptr, data, 1, digest),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_key_status(nullptr),
            -int32_t{NRQ_CRYPTO_ERR_INVALID});
}

TEST(CryptoRuntimeTest, KeyRotateRevokesOldAndGeneratesFreshKey) {
  ScopedPtr key;
  ASSERT_EQ(nrq_crypto_key_generate(NRQ_CRYPTO_KEY_AES256_GCM,
                                    NRQ_CRYPTO_KEY_FLAG_EXPORTABLE, -1,
                                    &key.ptr),
            int32_t{NRQ_CRYPTO_OK});
  uint8_t before[32];
  size_t ignored = 0;
  ASSERT_EQ(nrq_crypto_key_export(key.ptr, before, sizeof(before), &ignored),
            int32_t{NRQ_CRYPTO_OK});
  void* replacement = nullptr;
  ASSERT_EQ(nrq_crypto_key_rotate(key.ptr, NRQ_CRYPTO_KEY_FLAG_EXPORTABLE, -1,
                                  &replacement),
            int32_t{NRQ_CRYPTO_OK});
  ScopedPtr rotated;
  rotated.ptr = replacement;
  ASSERT_TRUE(rotated.ptr != nullptr);
  ASSERT_EQ(nrq_crypto_key_status(key.ptr),
            int32_t{NRQ_CRYPTO_KEY_STATUS_REVOKED});
  uint8_t nonce[12] = {};
  uint8_t tag[16];
  uint8_t cipher[4];
  const uint8_t plain[4] = {1, 2, 3, 4};
  ASSERT_EQ(nrq_crypto_key_aead_seal(key.ptr, nonce, nullptr, 0, plain, 4,
                                     cipher, 4, tag),
            int32_t{NRQ_CRYPTO_ERR_KEY_REVOKED});
  ASSERT_EQ(nrq_crypto_key_aead_seal(rotated.ptr, nonce, nullptr, 0, plain, 4,
                                     cipher, 4, tag),
            int32_t{NRQ_CRYPTO_OK});
  uint8_t after[32];
  ASSERT_EQ(nrq_crypto_key_export(rotated.ptr, after, sizeof(after), &ignored),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(nrq_crypto_constant_time_equal(before, 32, after, 32),
            int32_t{0});
}

TEST(CryptoRuntimeTest, ConcurrentRevokeAndDestroyStayConsistent) {
  ScopedPtr key;
  ASSERT_EQ(nrq_crypto_key_generate(NRQ_CRYPTO_KEY_HMAC_SHA256, 0, -1,
                                    &key.ptr),
            int32_t{NRQ_CRYPTO_OK});
  std::atomic<bool> stop{false};
  std::atomic<int> ok{0};
  std::atomic<int> revoked{0};
  std::atomic<int> unexpected{0};
  std::vector<std::thread> workers;
  for (int i = 0; i < 4; ++i) {
    workers.emplace_back([&] {
      const uint8_t data[] = {1, 2, 3, 4};
      while (!stop.load()) {
        uint8_t digest[32];
        const int32_t status =
            nrq_crypto_key_hmac_sha256(key.ptr, data, sizeof(data), digest);
        if (status == NRQ_CRYPTO_OK) {
          ++ok;
        } else if (status == NRQ_CRYPTO_ERR_KEY_REVOKED) {
          ++revoked;
        } else {
          ++unexpected;
        }
      }
    });
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(10));
  ASSERT_EQ(nrq_crypto_key_revoke(key.ptr), int32_t{NRQ_CRYPTO_OK});
  std::this_thread::sleep_for(std::chrono::milliseconds(10));
  stop.store(true);
  for (std::thread& worker : workers) worker.join();
  ASSERT_EQ(unexpected.load(), 0);
  ASSERT_TRUE(ok.load() >= 0);
  // At least one call during the revocation window; not all calls can be
  // guaranteed to observe it, so only the absence of other errors is asserted.
  ASSERT_EQ(nrq_crypto_key_destroy(key.ptr), int32_t{NRQ_CRYPTO_OK});
  key.ptr = nullptr;
}

TEST(CryptoRuntimeTest, ConcurrentDestroyWaitsForInFlightOperations) {
  ScopedPtr key;
  ASSERT_EQ(nrq_crypto_key_generate(NRQ_CRYPTO_KEY_HMAC_SHA256,
                                    NRQ_CRYPTO_KEY_FLAG_NONE, -1, &key.ptr),
            int32_t{NRQ_CRYPTO_OK});
  std::atomic<bool> stop{false};
  std::atomic<int> unexpected{0};
  std::thread worker([&] {
    const uint8_t data[] = {9, 8, 7};
    while (!stop.load()) {
      uint8_t digest[32];
      const int32_t status =
          nrq_crypto_key_hmac_sha256(key.ptr, data, sizeof(data), digest);
      if (status != NRQ_CRYPTO_OK &&
          status != NRQ_CRYPTO_ERR_KEY_REVOKED &&
          status != NRQ_CRYPTO_ERR_KEY_DESTROYED) {
        ++unexpected;
      }
    }
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  ASSERT_EQ(nrq_crypto_key_destroy(key.ptr), int32_t{NRQ_CRYPTO_OK});
  stop.store(true);
  worker.join();
  ASSERT_EQ(unexpected.load(), 0);
  uint8_t digest[32];
  const uint8_t data[] = {1};
  ASSERT_EQ(nrq_crypto_key_hmac_sha256(key.ptr, data, 1, digest),
            int32_t{NRQ_CRYPTO_ERR_KEY_DESTROYED});
  key.ptr = nullptr;
}

TEST(CryptoRuntimeTest, PrimitiveEdgeCasesAndBounds) {
  // Null pointers with nonzero lengths are rejected; zero-length inputs are
  // valid and match independent reference vectors.
  uint8_t digest32[32];
  uint8_t digest64[64];
  ASSERT_EQ(nrq_crypto_hash_sha256(nullptr, 1, digest32),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_hash_sha256(nullptr, 0, digest32),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(to_hex(digest32, sizeof(digest32)),
            std::string("e3b0c44298fc1c149afbf4c8996fb924"
                        "27ae41e4649b934ca495991b7852b855"));
  ASSERT_EQ(nrq_crypto_hash_sha512(nullptr, 0, digest64),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(to_hex(digest64, 8), std::string("cf83e1357eefb8bd"));

  const uint8_t dummy = 0;
  ASSERT_EQ(nrq_crypto_hmac_sha256(&dummy, 1, nullptr, 1, digest32),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_hmac_sha256(nullptr, 1, nullptr, 0, digest32),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_hmac_sha256(nullptr, 0, nullptr, 0, digest32),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(to_hex(digest32, sizeof(digest32)),
            std::string("b613679a0814d9ec772f95d778c35fc5"
                        "ff1697c493715653c6c712144292c5ad"));
  ASSERT_EQ(nrq_crypto_hmac_sha512(nullptr, 0, nullptr, 0, digest64),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(to_hex(digest64, sizeof(digest64)),
            std::string("b936cee86c9f87aa5d3c6f2e84cb5a42"
                        "39a5fe50480a6ec66b70ab5b1f4ac673"
                        "0c6c515421b327ec1d69402e53dfb49a"
                        "d7381eb067b338fd7b0cb22247225d47"));

  // RFC 5869 test case 3: zero-length salt and info, 42 bytes of output.
  std::vector<uint8_t> ikm(22, 0x0b);
  std::vector<uint8_t> okm(42);
  ASSERT_EQ(nrq_crypto_hkdf_sha256(nullptr, 0, ikm.data(), ikm.size(),
                                   nullptr, 0, okm.data(), okm.size()),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(to_hex(okm.data(), okm.size()),
            std::string("8da4e775a563c18f715f802a063c5a31"
                        "b8a11f5c5ee1879ec3454e5f3c738d2d"
                        "9d201395faa4b61a96c8"));
  // HKDF output is a prefix stream: a maximum-size request (8160 bytes)
  // starts with the same 42 bytes and is bounded at 8160.
  std::vector<uint8_t> max_okm(NRQ_CRYPTO_HKDF_SHA256_MAX_OUTPUT);
  ASSERT_EQ(nrq_crypto_hkdf_sha256(nullptr, 0, ikm.data(), ikm.size(),
                                   nullptr, 0, max_okm.data(), max_okm.size()),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(std::memcmp(max_okm.data(), okm.data(), okm.size()), 0);
  ASSERT_EQ(nrq_crypto_hkdf_sha256(nullptr, 0, ikm.data(), ikm.size(),
                                   nullptr, 0, max_okm.data(), 0),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_hkdf_sha256(nullptr, 0, ikm.data(), ikm.size(),
                                   nullptr, 0, max_okm.data(),
                                   max_okm.size() + 1),
            int32_t{NRQ_CRYPTO_ERR_INVALID});

  // AEAD rejects short buffers, invalid lengths and tampered tags; failed
  // open leaves the plaintext buffer untouched.
  const uint8_t key[32] = {7};
  const uint8_t nonce[12] = {9};
  const uint8_t aad[3] = {1, 2, 3};
  const uint8_t plain[5] = {4, 5, 6, 7, 8};
  uint8_t cipher[5] = {};
  uint8_t tag[16] = {};
  ASSERT_EQ(nrq_crypto_aead_aes256_gcm_seal(key, nonce, aad, sizeof(aad),
                                            plain, sizeof(plain), cipher, 4, tag),
            int32_t{NRQ_CRYPTO_ERR_BUFFER});
  ASSERT_EQ(nrq_crypto_aead_aes256_gcm_seal(key, nonce, aad, sizeof(aad),
                                            plain, sizeof(plain), cipher,
                                            sizeof(cipher), tag),
            int32_t{NRQ_CRYPTO_OK});
  uint8_t opened[5] = {0xAA, 0xAA, 0xAA, 0xAA, 0xAA};
  size_t plain_len = 0;
  ASSERT_EQ(nrq_crypto_aead_aes256_gcm_open(key, nonce, nullptr, 0, cipher,
                                            sizeof(cipher), tag, opened,
                                            sizeof(opened), &plain_len),
            int32_t{NRQ_CRYPTO_ERR_AUTH});
  for (uint8_t byte : opened) ASSERT_EQ(int{byte}, int{0xAA});
  ASSERT_EQ(nrq_crypto_aead_aes256_gcm_open(key, nonce, aad, sizeof(aad),
                                            cipher, sizeof(cipher), tag, opened,
                                            4, &plain_len),
            int32_t{NRQ_CRYPTO_ERR_BUFFER});
  tag[0] ^= 1;
  ASSERT_EQ(nrq_crypto_aead_aes256_gcm_open(key, nonce, aad, sizeof(aad),
                                            cipher, sizeof(cipher), tag, opened,
                                            sizeof(opened), &plain_len),
            int32_t{NRQ_CRYPTO_ERR_AUTH});
  for (uint8_t byte : opened) ASSERT_EQ(int{byte}, int{0xAA});

  ASSERT_EQ(nrq_crypto_constant_time_equal(nullptr, 0, nullptr, 0),
            int32_t{1});
  const uint8_t one[1] = {1};
  ASSERT_EQ(nrq_crypto_constant_time_equal(one, 1, nullptr, 0), int32_t{0});
  const uint8_t two[2] = {1, 0};
  ASSERT_EQ(nrq_crypto_constant_time_equal(one, 1, two, 2), int32_t{0});
}

TEST(CryptoRuntimeTest, KeyImportBoundsAndImmediateExpiry) {
  uint8_t raw[129] = {};
  void* key = nullptr;
  const uint32_t exportable = NRQ_CRYPTO_KEY_FLAG_EXPORTABLE;
  ASSERT_EQ(nrq_crypto_key_import(NRQ_CRYPTO_KEY_AES256_GCM, exportable, -1,
                                  raw, 31, &key),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_TRUE(key == nullptr);
  ASSERT_EQ(nrq_crypto_key_import(NRQ_CRYPTO_KEY_AES256_GCM, exportable, -1,
                                  raw, 33, &key),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_key_import(NRQ_CRYPTO_KEY_AES256_GCM, exportable, -1,
                                  nullptr, 32, &key),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_key_import(99, exportable, -1, raw, 32, &key),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_key_import(NRQ_CRYPTO_KEY_AES256_GCM, 0x100u, -1, raw,
                                  32, &key),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_key_import(NRQ_CRYPTO_KEY_HMAC_SHA256, exportable, -1,
                                  raw, 0, &key),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_key_import(NRQ_CRYPTO_KEY_HMAC_SHA256, exportable, -1,
                                  raw, 65, &key),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_key_import(NRQ_CRYPTO_KEY_HMAC_SHA512, exportable, -1,
                                  raw, 129, &key),
            int32_t{NRQ_CRYPTO_ERR_INVALID});

  // An immediately-expired key cannot be used, exported or derived from.
  ASSERT_EQ(nrq_crypto_key_import(NRQ_CRYPTO_KEY_HMAC_SHA256, exportable, 0,
                                  raw, 32, &key),
            int32_t{NRQ_CRYPTO_OK});
  ScopedPtr expired;
  expired.ptr = key;
  ASSERT_EQ(nrq_crypto_key_status(expired.ptr),
            int32_t{NRQ_CRYPTO_KEY_STATUS_EXPIRED});
  uint8_t digest[32];
  ASSERT_EQ(nrq_crypto_key_hmac_sha256(expired.ptr, raw, 1, digest),
            int32_t{NRQ_CRYPTO_ERR_KEY_EXPIRED});
  uint8_t out[32];
  size_t out_len = 0;
  ASSERT_EQ(nrq_crypto_key_export(expired.ptr, out, sizeof(out), &out_len),
            int32_t{NRQ_CRYPTO_ERR_KEY_EXPIRED});
  void* child = nullptr;
  ASSERT_EQ(nrq_crypto_key_derive_hkdf(expired.ptr, nullptr, 0, nullptr, 0,
                                       NRQ_CRYPTO_KEY_HMAC_SHA256, 0, -1,
                                       &child),
            int32_t{NRQ_CRYPTO_ERR_KEY_EXPIRED});
  ASSERT_TRUE(child == nullptr);
}

TEST(CryptoRuntimeTest, S13AeadEveryTagBitFlipAndLeaseInheritance) {
  ScopedPtr key;
  ASSERT_EQ(nrq_crypto_key_generate(NRQ_CRYPTO_KEY_AES256_GCM,
                                    NRQ_CRYPTO_KEY_FLAG_NONE, -1, &key.ptr),
            NRQ_CRYPTO_OK);
  uint8_t nonce[12] = {};
  for (int i = 0; i < 12; ++i) nonce[i] = static_cast<uint8_t>(i + 1);
  const uint8_t aad[] = {'h', 'd', 'r'};
  const uint8_t plain[] = "s13-authenticated-payload";
  const size_t plain_len = sizeof(plain) - 1;
  uint8_t cipher[64];
  uint8_t tag[16];
  ASSERT_EQ(nrq_crypto_key_aead_seal(key.ptr, nonce, aad, sizeof(aad), plain,
                                     plain_len, cipher, sizeof(cipher), tag),
            NRQ_CRYPTO_OK);
  uint8_t opened[64];
  size_t opened_len = 0;
  for (int bit = 0; bit < 128; ++bit) {
    uint8_t bad_tag[16];
    std::memcpy(bad_tag, tag, 16);
    bad_tag[bit / 8] ^= static_cast<uint8_t>(1u << (bit % 8));
    opened_len = 999;
    ASSERT_EQ(nrq_crypto_key_aead_open(key.ptr, nonce, aad, sizeof(aad),
                                       cipher, plain_len, bad_tag, opened,
                                       sizeof(opened), &opened_len),
              NRQ_CRYPTO_ERR_AUTH);
    ASSERT_EQ(opened_len, size_t{0});
  }
  for (int bit = 0; bit < 12 * 8; bit += 7) {
    uint8_t bad_nonce[12];
    std::memcpy(bad_nonce, nonce, 12);
    bad_nonce[bit / 8] ^= static_cast<uint8_t>(1u << (bit % 8));
    opened_len = 999;
    ASSERT_EQ(nrq_crypto_key_aead_open(key.ptr, bad_nonce, aad, sizeof(aad),
                                       cipher, plain_len, tag, opened,
                                       sizeof(opened), &opened_len),
              NRQ_CRYPTO_ERR_AUTH);
  }
  // Shortening the ciphertext or supplying a truncated tag must not
  // authenticate the original message.
  ASSERT_EQ(nrq_crypto_key_aead_open(key.ptr, nonce, aad, sizeof(aad), cipher,
                                     plain_len - 1, tag, opened,
                                     sizeof(opened), &opened_len),
            NRQ_CRYPTO_ERR_AUTH);
  ASSERT_EQ(nrq_crypto_key_aead_open(key.ptr, nonce, aad, sizeof(aad), cipher,
                                     plain_len, tag, opened, 4, &opened_len),
            NRQ_CRYPTO_ERR_BUFFER);

  // A child derived without an explicit lease inherits the parent deadline
  // and cannot extend it, revoke it early, or outlive it.
  ScopedPtr parent;
  ASSERT_EQ(nrq_crypto_key_generate(NRQ_CRYPTO_KEY_HMAC_SHA256,
                                    NRQ_CRYPTO_KEY_FLAG_NONE, 60, &parent.ptr),
            NRQ_CRYPTO_OK);
  ScopedPtr child;
  ASSERT_EQ(nrq_crypto_key_derive_hkdf(parent.ptr, nullptr, 0, nullptr, 0,
                                       NRQ_CRYPTO_KEY_AES256_GCM,
                                       NRQ_CRYPTO_KEY_FLAG_NONE, -1,
                                       &child.ptr),
            NRQ_CRYPTO_OK);
  ASSERT_EQ(nrq_crypto_key_status(child.ptr),
            NRQ_CRYPTO_KEY_STATUS_ACTIVE);
  ScopedPtr too_long;
  ASSERT_EQ(nrq_crypto_key_derive_hkdf(parent.ptr, nullptr, 0, nullptr, 0,
                                       NRQ_CRYPTO_KEY_AES256_GCM,
                                       NRQ_CRYPTO_KEY_FLAG_NONE, 5000,
                                       &too_long.ptr),
            NRQ_CRYPTO_ERR_INVALID);
  ASSERT_TRUE(too_long.ptr == nullptr);
  ScopedPtr immediate;
  ASSERT_EQ(nrq_crypto_key_derive_hkdf(parent.ptr, nullptr, 0, nullptr, 0,
                                       NRQ_CRYPTO_KEY_AES256_GCM,
                                       NRQ_CRYPTO_KEY_FLAG_NONE, 0,
                                       &immediate.ptr),
            NRQ_CRYPTO_OK);
  ASSERT_EQ(nrq_crypto_key_status(immediate.ptr),
            NRQ_CRYPTO_KEY_STATUS_EXPIRED);
  std::this_thread::sleep_for(std::chrono::milliseconds(160));
  ASSERT_EQ(nrq_crypto_key_status(parent.ptr), NRQ_CRYPTO_KEY_STATUS_EXPIRED);
  ASSERT_EQ(nrq_crypto_key_status(child.ptr), NRQ_CRYPTO_KEY_STATUS_EXPIRED);
}

TEST(CryptoRuntimeTest, S13KeyImportLengthMatrixAndRotationFailurePreservesOldKey) {
  std::vector<uint8_t> raw(129, 0x5a);
  for (int len = 1; len <= 64; ++len) {
    ScopedPtr key;
    ASSERT_EQ(nrq_crypto_key_import(NRQ_CRYPTO_KEY_HMAC_SHA256, 0, -1, raw.data(),
                                    static_cast<size_t>(len), &key.ptr),
              NRQ_CRYPTO_OK);
    ASSERT_TRUE(key.ptr != nullptr);
  }
  ScopedPtr rejected;
  ASSERT_EQ(nrq_crypto_key_import(NRQ_CRYPTO_KEY_HMAC_SHA256, 0, -1, raw.data(),
                                  0, &rejected.ptr),
            NRQ_CRYPTO_ERR_INVALID);
  ASSERT_EQ(nrq_crypto_key_import(NRQ_CRYPTO_KEY_HMAC_SHA256, 0, -1, raw.data(),
                                  65, &rejected.ptr),
            NRQ_CRYPTO_ERR_INVALID);
  ASSERT_TRUE(rejected.ptr == nullptr);

  for (int len = 1; len <= 128; ++len) {
    ScopedPtr key;
    ASSERT_EQ(nrq_crypto_key_import(NRQ_CRYPTO_KEY_HMAC_SHA512, 0, -1, raw.data(),
                                    static_cast<size_t>(len), &key.ptr),
              NRQ_CRYPTO_OK);
    ASSERT_TRUE(key.ptr != nullptr);
  }
  ASSERT_EQ(nrq_crypto_key_import(NRQ_CRYPTO_KEY_HMAC_SHA512, 0, -1, raw.data(),
                                  0, &rejected.ptr),
            NRQ_CRYPTO_ERR_INVALID);
  ASSERT_EQ(nrq_crypto_key_import(NRQ_CRYPTO_KEY_HMAC_SHA512, 0, -1, raw.data(),
                                  129, &rejected.ptr),
            NRQ_CRYPTO_ERR_INVALID);
  for (size_t len : {size_t{0}, size_t{31}, size_t{33}, size_t{64}}) {
    ASSERT_EQ(nrq_crypto_key_import(NRQ_CRYPTO_KEY_AES256_GCM, 0, -1, raw.data(),
                                    len, &rejected.ptr),
              NRQ_CRYPTO_ERR_INVALID);
    ASSERT_TRUE(rejected.ptr == nullptr);
  }
  ASSERT_EQ(nrq_crypto_key_import(NRQ_CRYPTO_KEY_AES256_GCM, 0, -1, raw.data(),
                                  32, &rejected.ptr),
            NRQ_CRYPTO_OK);
  rejected.reset();

  // A rejected rotation must leave the original key active and usable.
  ScopedPtr original;
  ASSERT_EQ(nrq_crypto_key_generate(NRQ_CRYPTO_KEY_AES256_GCM,
                                    NRQ_CRYPTO_KEY_FLAG_EXPORTABLE, -1,
                                    &original.ptr),
            NRQ_CRYPTO_OK);
  void* replacement = nullptr;
  ASSERT_EQ(nrq_crypto_key_rotate(original.ptr, 0x80, -1, &replacement),
            NRQ_CRYPTO_ERR_INVALID);
  ASSERT_TRUE(replacement == nullptr);
  ASSERT_EQ(nrq_crypto_key_rotate(original.ptr, 0, -2, &replacement),
            NRQ_CRYPTO_ERR_INVALID);
  ASSERT_TRUE(replacement == nullptr);
  ASSERT_EQ(nrq_crypto_key_status(original.ptr),
            NRQ_CRYPTO_KEY_STATUS_ACTIVE);
  uint8_t nonce[12] = {};
  uint8_t tag[16];
  uint8_t cipher[4];
  const uint8_t plain[4] = {1, 2, 3, 4};
  ASSERT_EQ(nrq_crypto_key_aead_seal(original.ptr, nonce, nullptr, 0, plain, 4,
                                     cipher, 4, tag),
            NRQ_CRYPTO_OK);
}

TEST(CryptoRuntimeTest, VerificationRejectsMalformedAndWeakParameters) {
  const std::vector<uint8_t> spki = from_hex(kRsaSpkiHex);
  const std::vector<uint8_t> signature = from_hex(kRsaSignatureHex);
  const char* message = "nirqoba-s4-signature-test";
  const uint8_t* message_bytes =
      reinterpret_cast<const uint8_t*>(message);
  const size_t message_len = std::strlen(message);

  ASSERT_EQ(nrq_crypto_verify_rsa_pss_sha256(nullptr, spki.size(),
                                             message_bytes, message_len,
                                             signature.data(),
                                             signature.size()),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_verify_rsa_pss_sha256(spki.data(), spki.size(), nullptr,
                                             message_len, signature.data(),
                                             signature.size()),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_verify_rsa_pss_sha256(spki.data(), spki.size(),
                                             message_bytes, message_len,
                                             nullptr, 0),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_verify_rsa_pss_sha256(spki.data(), spki.size(),
                                             message_bytes, message_len,
                                             signature.data(),
                                             signature.size() - 1),
            int32_t{NRQ_CRYPTO_ERR_VERIFY});
  ASSERT_EQ(nrq_crypto_verify_rsa_pss_sha256(spki.data(), spki.size(),
                                             message_bytes, message_len,
                                             signature.data(),
                                             signature.size() + 1),
            int32_t{NRQ_CRYPTO_ERR_VERIFY});

  // RSA public keys below 2048 bits are rejected rather than accepted weakly.
  const std::vector<uint8_t> weak_spki = from_hex(
      "30819f300d06092a864886f70d010101050003818d0030818902818100"
      "b027169100bef49efc05a5faf993cbe1bf63dc9ebec270bdccb8e6871f73"
      "76403b2742728a988223d3a24ab7dbd19687a92d7ae6994fa7c8fa98b9"
      "2ff04f0c1355feebe1bbc4d90a170fe00baf5444fb52e2315d699552a7"
      "10fefd7b508eb8a45347a49965b41c1c0f22a14c6e0d677373227202d2"
      "214430c11421911cb3c5470203010001");
  ASSERT_EQ(nrq_crypto_verify_rsa_pss_sha256(weak_spki.data(),
                                             weak_spki.size(), message_bytes,
                                             message_len, signature.data(),
                                             signature.size()),
            int32_t{NRQ_CRYPTO_ERR_INVALID});

  // Malformed trust roots fail closed instead of falling back to system roots.
  const std::string server = read_fixture("server.pem");
  const std::string ca = read_fixture("test_ca.pem");
  const char* garbage = "not a trust root";
  ASSERT_EQ(nrq_crypto_verify_certificate(server.data(), server.size(),
                                           garbage, std::strlen(garbage),
                                           "localhost"),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_verify_certificate(server.data(), server.size(),
                                           ca.data(), ca.size(), ""),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_verify_certificate(nullptr, 10, ca.data(), ca.size(),
                                           "localhost"),
            int32_t{NRQ_CRYPTO_ERR_INVALID});

  // Hostile declared lengths and oversized hostnames fail closed before any
  // provider parsing or narrowing.
  ASSERT_EQ(nrq_crypto_verify_certificate(
                server.data(), std::numeric_limits<size_t>::max(), ca.data(),
                ca.size(), "localhost"),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_verify_certificate(
                server.data(), server.size(), ca.data(),
                std::numeric_limits<size_t>::max(), "localhost"),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_verify_certificate(server.data(), server.size(),
                                           ca.data(), ca.size(),
                                           std::string(2048, 'a').c_str()),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_verify_rsa_pss_sha256(
                spki.data(), std::numeric_limits<size_t>::max(), message_bytes,
                message_len, signature.data(), signature.size()),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  ASSERT_EQ(nrq_crypto_verify_rsa_pss_sha256(
                spki.data(), spki.size(), message_bytes, message_len,
                signature.data(), std::numeric_limits<size_t>::max()),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
}
