// Artifact signature envelope and trust store (S6, 1.262-beta).
//
// Signatures authenticate a payload (a provenance or attestation document) to
// a key. They are built on the S4 runtime crypto ABI:
//   * hmac-sha256-v1 signs and verifies with a shared secret supplied out of
//     band; the trust store lists the active/revoked key identifier but never
//     stores the secret.
//   * rsa-pss-sha256-v1 verifies against an RSA public key (DER SPKI) stored
//     in the trust store. This milestone signs only with HMAC; externally
//     produced RSA-PSS signatures over the exact payload bytes verify here.
//
// Hashing and integrity footers are not authenticity. A valid signature proves
// key possession over these bytes, not that the artifact is safe.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "nirqoba/SupplyChain/Digest.h"

namespace nirq::supplychain {

inline constexpr std::string_view kSignatureHeader = "NIRQOBA-SIGNATURE-V1";
inline constexpr std::string_view kTrustStoreHeader = "NIRQOBA-TRUST-V1";
inline constexpr std::string_view kHmacSha256V1 = "hmac-sha256-v1";
inline constexpr std::string_view kRsaPssSha256V1 = "rsa-pss-sha256-v1";

struct SignatureEnvelope {
  std::string format_version = "1";
  std::string algorithm;
  std::string key_id;
  std::string payload_sha256;
  std::uint64_t payload_size = 0;
  std::string signature_hex;

  bool to_text(std::string& out, std::string& error) const;
  static bool parse(std::string_view text, SignatureEnvelope& out,
                    std::string& error);
  bool content_digest(FileDigest& out, std::string& error) const;
};

struct TrustKey {
  std::string key_id;
  std::string algorithm;
  std::string state = "active";  // "active" | "revoked"
  // DER SubjectPublicKeyInfo for rsa-pss-sha256-v1; empty for HMAC keys.
  std::vector<std::uint8_t> material;
};

struct TrustStore {
  std::string format_version = "1";
  std::vector<TrustKey> keys;

  bool to_text(std::string& out, std::string& error) const;
  static bool parse(std::string_view text, TrustStore& out,
                    std::string& error);
  const TrustKey* find(std::string_view key_id) const;
};

std::string bytes_to_hex(const std::vector<std::uint8_t>& bytes);
bool hex_to_bytes(std::string_view hex, std::vector<std::uint8_t>& out);

// Key identifiers: "<prefix>-" + first 16 lowercase hex of SHA-256(material),
// with prefix "hmac" for symmetric keys and "rsa" for RSA SPKI DER.
std::string hmac_key_id(const std::vector<std::uint8_t>& key);
std::string rsa_key_id(const std::vector<std::uint8_t>& spki_der);

// Signs payload bytes with HMAC-SHA256 through the S4 runtime provider. The
// key must be 16..64 bytes and is never included in the envelope or errors.
bool sign_hmac_sha256(const std::vector<std::uint8_t>& key,
                      std::string_view payload, SignatureEnvelope& out,
                      std::string& error);

// Verifies an envelope against payload bytes and an explicit trust store.
// For HMAC, the shared key file bytes must be supplied; for RSA-PSS, the
// public key material is read from the trust store. Revoked, unknown,
// mismatched or unsupported keys fail closed with an explicit error.
bool verify_signature(const SignatureEnvelope& envelope, std::string_view payload,
                      const TrustStore& trust_store,
                      const std::vector<std::uint8_t>* hmac_key,
                      std::string& error);

// Direct RSA-PSS/SHA-256 verification using the S4 ABI (public key DER SPKI).
bool verify_rsa_pss_sha256(const std::vector<std::uint8_t>& spki_der,
                           std::string_view payload,
                           const std::vector<std::uint8_t>& signature,
                           std::string& error);

}  // namespace nirq::supplychain
