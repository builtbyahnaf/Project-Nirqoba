// S6 signature envelope, trust store and policy unit tests (1.262-beta).
#include "test_harness.h"

#include <string>
#include <vector>

#include "nirqoba/NVE/ProofCrypto.h"
#include "nirqoba/SupplyChain/Policy.h"
#include "nirqoba/SupplyChain/Signature.h"

using namespace nirq::supplychain;

namespace {

std::vector<std::uint8_t> sample_key(std::uint8_t seed) {
  std::vector<std::uint8_t> key(32);
  for (std::size_t i = 0; i < key.size(); ++i) {
    key[i] = static_cast<std::uint8_t>(seed + i * 13);
  }
  return key;
}

TrustStore store_with(const std::vector<std::uint8_t>& key, bool revoked) {
  TrustStore store;
  TrustKey entry;
  entry.key_id = hmac_key_id(key);
  entry.algorithm = std::string(kHmacSha256V1);
  entry.state = revoked ? "revoked" : "active";
  store.keys.push_back(entry);
  return store;
}

}  // namespace

TEST(SupplyChainSignature, HmacSignVerifyAndFailures) {
  const auto key = sample_key(7);
  const std::string payload = "NIRQOBA-ATTESTATION-V1\nexample\n";
  SignatureEnvelope envelope;
  std::string error;
  ASSERT_TRUE(sign_hmac_sha256(key, payload, envelope, error));
  ASSERT_EQ(envelope.algorithm, std::string(kHmacSha256V1));
  ASSERT_EQ(envelope.key_id, hmac_key_id(key));
  std::string text;
  ASSERT_TRUE(envelope.to_text(text, error));
  SignatureEnvelope parsed;
  ASSERT_TRUE(SignatureEnvelope::parse(text, parsed, error));
  const TrustStore store = store_with(key, false);
  ASSERT_TRUE(verify_signature(parsed, payload, store, &key, error));

  // Wrong payload, wrong key, revoked key and unknown key fail closed.
  ASSERT_FALSE(verify_signature(parsed, payload + "x", store, &key, error));
  const auto other = sample_key(99);
  ASSERT_FALSE(verify_signature(parsed, payload, store, &other, error));
  const TrustStore revoked = store_with(key, true);
  ASSERT_FALSE(verify_signature(parsed, payload, revoked, &key, error));
  const TrustStore empty;
  ASSERT_FALSE(verify_signature(parsed, payload, empty, &key, error));
  ASSERT_FALSE(verify_signature(parsed, payload, store, nullptr, error));

  // Tampered signature or envelope fields are rejected.
  SignatureEnvelope tampered = parsed;
  tampered.signature_hex[0] =
      tampered.signature_hex[0] == 'a' ? 'b' : 'a';
  ASSERT_FALSE(verify_signature(tampered, payload, store, &key, error));
  std::string tampered_text = text;
  tampered_text[tampered_text.find("payload_sha256=") + 20] = '0';
  SignatureEnvelope parse_bad;
  ASSERT_FALSE(SignatureEnvelope::parse(tampered_text, parse_bad, error));
  // Weak or malformed keys are rejected by signing and verification.
  ASSERT_FALSE(sign_hmac_sha256(std::vector<std::uint8_t>(8, 1), payload,
                               envelope, error));
  ASSERT_EQ(sign_hmac_sha256(key, payload, envelope, error), true);
}

TEST(SupplyChainSignature, TrustStoreNeverStoresHmacSecrets) {
  const auto key = sample_key(3);
  TrustStore store = store_with(key, false);
  TrustKey leaky;
  leaky.key_id = hmac_key_id(key);
  leaky.algorithm = std::string(kHmacSha256V1);
  leaky.material = key;
  store.keys.push_back(leaky);
  std::string text;
  std::string error;
  ASSERT_FALSE(store.to_text(text, error));

  TrustStore valid = store_with(key, false);
  ASSERT_TRUE(valid.to_text(text, error));
  TrustStore parsed;
  ASSERT_TRUE(TrustStore::parse(text, parsed, error));
  ASSERT_TRUE(parsed.find(hmac_key_id(key)) != nullptr);
  ASSERT_TRUE(parsed.find("hmac-0000000000000000") == nullptr);

  // A revoked trusted key still serializes but verification rejects it.
  TrustStore revoked = store_with(key, true);
  ASSERT_TRUE(revoked.to_text(text, error));
  SignatureEnvelope envelope;
  ASSERT_TRUE(sign_hmac_sha256(key, "payload", envelope, error));
  ASSERT_FALSE(verify_signature(envelope, "payload", revoked, &key, error));
}

TEST(SupplyChainSignature, RsaVerificationFailsClosedOnBadInput) {
  const std::string payload = "payload";
  std::string error;
  ASSERT_FALSE(verify_rsa_pss_sha256({1, 2, 3}, payload, {4, 5}, error));
  const std::vector<std::uint8_t> material = {0x30, 0x82, 0x01, 0x22};
  TrustStore store;
  TrustKey entry;
  entry.key_id = rsa_key_id(material);
  entry.algorithm = std::string(kRsaPssSha256V1);
  entry.state = "active";
  entry.material = material;
  store.keys.push_back(entry);
  std::string text;
  ASSERT_TRUE(store.to_text(text, error));
  TrustStore parsed;
  ASSERT_TRUE(TrustStore::parse(text, parsed, error));

  SignatureEnvelope envelope;
  envelope.algorithm = std::string(kRsaPssSha256V1);
  envelope.key_id = entry.key_id;
  envelope.payload_sha256 = nirq::nve::proof::sha256_hex(payload);
  envelope.payload_size = payload.size();
  envelope.signature_hex = std::string(512, 'a');
  ASSERT_TRUE(envelope.to_text(text, error));
  SignatureEnvelope parsed_envelope;
  ASSERT_TRUE(SignatureEnvelope::parse(text, parsed_envelope, error));
  ASSERT_FALSE(verify_signature(parsed_envelope, payload, parsed, nullptr,
                                error));
  ASSERT_TRUE(error.find("RSA-PSS") != std::string::npos);

  // Trust store with mismatched RSA key id is rejected.
  TrustStore mismatched;
  TrustKey bad;
  bad.key_id = "rsa-0000000000000000";
  bad.algorithm = std::string(kRsaPssSha256V1);
  bad.material = material;
  mismatched.keys.push_back(bad);
  ASSERT_FALSE(mismatched.to_text(text, error));
}

TEST(SupplyChainSignature, S13EnvelopeMutationAndTruncationFuzz) {
  const auto key = sample_key(21);
  const std::string payload = "NIRQOBA-ATTESTATION-V1\ns13\n";
  SignatureEnvelope envelope;
  std::string error;
  ASSERT_TRUE(sign_hmac_sha256(key, payload, envelope, error));
  std::string text;
  ASSERT_TRUE(envelope.to_text(text, error));
  SignatureEnvelope parsed;
  ASSERT_TRUE(SignatureEnvelope::parse(text, parsed, error));
  const TrustStore store = store_with(key, false);
  ASSERT_TRUE(verify_signature(parsed, payload, store, &key, error));

  for (std::size_t pos = 0; pos < text.size(); pos += 3) {
    std::string mutated = text;
    mutated[pos] = static_cast<char>(
        static_cast<unsigned char>(mutated[pos]) ^ 0x20u);
    SignatureEnvelope candidate;
    std::string parse_error;
    if (SignatureEnvelope::parse(mutated, candidate, parse_error)) {
      std::string verify_error;
      ASSERT_FALSE(
          verify_signature(candidate, payload, store, &key, verify_error));
    }
  }
  for (std::size_t len = 0; len < text.size(); len += 2) {
    SignatureEnvelope candidate;
    std::string parse_error;
    ASSERT_FALSE(
        SignatureEnvelope::parse(text.substr(0, len), candidate, parse_error));
  }

  // Envelope parse rejects non-hex signatures and wrong payload digests.
  std::string bad_hex = text;
  const std::size_t sig_pos = bad_hex.find("signature=");
  ASSERT_TRUE(sig_pos != std::string::npos);
  const std::size_t hex_start = bad_hex.find('=', sig_pos) + 1;
  ASSERT_TRUE(hex_start < bad_hex.size());
  bad_hex[hex_start] = 'z';
  SignatureEnvelope reject_candidate;
  ASSERT_FALSE(SignatureEnvelope::parse(bad_hex, reject_candidate, error));
}

TEST(SupplyChainPolicy, CanonicalParseAndFailClosedRules) {
  SupplyChainPolicy policy;
  policy.require_provenance = true;
  policy.require_attestation = true;
  policy.require_signature = true;
  policy.require_lockfile = true;
  policy.require_audit = true;
  policy.rollback_mode = "enforce";
  policy.allowed_algorithms = {std::string(kRsaPssSha256V1),
                               std::string(kHmacSha256V1)};
  std::string text;
  std::string error;
  ASSERT_TRUE(policy.to_text(text, error));
  SupplyChainPolicy parsed;
  ASSERT_TRUE(SupplyChainPolicy::parse(text, parsed, error));
  ASSERT_TRUE(parsed.require_signature);
  ASSERT_TRUE(parsed.require_audit);
  ASSERT_TRUE(parsed.allows_algorithm(kHmacSha256V1));
  ASSERT_FALSE(parsed.allows_algorithm("md5"));

  SupplyChainPolicy invalid;
  invalid.require_signature = true;
  ASSERT_FALSE(invalid.to_text(text, error));
  invalid.allowed_algorithms = {"md5"};
  ASSERT_FALSE(invalid.to_text(text, error));
  invalid.allowed_algorithms = {std::string(kHmacSha256V1)};
  invalid.rollback_mode = "maybe";
  ASSERT_FALSE(invalid.to_text(text, error));

  // Unknown fields and tampering are rejected.
  SupplyChainPolicy valid;
  valid.allowed_algorithms = {std::string(kHmacSha256V1)};
  ASSERT_TRUE(valid.to_text(text, error));
  std::string tampered = text;
  tampered[tampered.find("require_provenance=false")] = 'X';
  ASSERT_FALSE(SupplyChainPolicy::parse(tampered, parsed, error));
}
