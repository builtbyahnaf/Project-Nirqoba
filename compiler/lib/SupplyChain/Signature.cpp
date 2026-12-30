#include "nirqoba/SupplyChain/Signature.h"

#include <algorithm>
#include <set>
#include <utility>

#include "nirqoba/NVE/ProofCrypto.h"
#include "nirqoba/SupplyChain/Canonical.h"
#include "nirqoba/runtime/crypto.h"

namespace nirq::supplychain {
namespace {

using nirq::nve::proof::constant_time_equal;
using nirq::nve::proof::sha256_hex;
using nirq::nve::proof::Sha256;

bool valid_key_id_shape(std::string_view key_id, std::string_view algorithm) {
  const std::string_view prefix =
      algorithm == kHmacSha256V1 ? std::string_view("hmac-")
                                 : std::string_view("rsa-");
  if (key_id.size() != prefix.size() + 16) return false;
  if (key_id.substr(0, prefix.size()) != prefix) return false;
  for (std::size_t i = prefix.size(); i < key_id.size(); ++i) {
    const char ch = key_id[i];
    if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) return false;
  }
  return true;
}

bool canonical_uint(std::string_view text, std::uint64_t& out) {
  if (text.empty() || (text.size() > 1 && text[0] == '0')) return false;
  return parse_uint64_decimal(text, out);
}

bool valid_hex_signature(std::string_view text, std::string_view algorithm) {
  if (text.empty() || text.size() % 2 != 0 || text.size() > 1024) return false;
  for (const char ch : text) {
    if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) return false;
  }
  if (algorithm == kHmacSha256V1) return text.size() == 64;
  if (algorithm == kRsaPssSha256V1) return text.size() >= 512;
  return false;
}

bool validate_envelope_fields(const SignatureEnvelope& envelope,
                              std::string& error) {
  if (envelope.format_version != "1") {
    error = "unsupported signature envelope format version";
    return false;
  }
  if (envelope.algorithm != kHmacSha256V1 &&
      envelope.algorithm != kRsaPssSha256V1) {
    error = "unsupported signature algorithm '" + envelope.algorithm + "'";
    return false;
  }
  if (!valid_key_id_shape(envelope.key_id, envelope.algorithm)) {
    error = "signature key identifier has the wrong shape for the algorithm";
    return false;
  }
  if (!is_sha256_hex(envelope.payload_sha256)) {
    error = "signature payload digest is not a SHA-256 hex value";
    return false;
  }
  if (!valid_hex_signature(envelope.signature_hex, envelope.algorithm)) {
    error = "signature value is malformed for the algorithm";
    return false;
  }
  return true;
}

}  // namespace

std::string bytes_to_hex(const std::vector<std::uint8_t>& bytes) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out;
  out.resize(bytes.size() * 2);
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    out[i * 2] = kHex[(bytes[i] >> 4u) & 0x0fu];
    out[i * 2 + 1] = kHex[bytes[i] & 0x0fu];
  }
  return out;
}

bool hex_to_bytes(std::string_view hex, std::vector<std::uint8_t>& out) {
  out.clear();
  if (hex.empty() || hex.size() % 2 != 0 || hex.size() > 131072) return false;
  out.resize(hex.size() / 2);
  auto nibble = [](char ch) -> int {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    return -1;
  };
  for (std::size_t i = 0; i < out.size(); ++i) {
    const int high = nibble(hex[i * 2]);
    const int low = nibble(hex[i * 2 + 1]);
    if (high < 0 || low < 0) {
      out.clear();
      return false;
    }
    out[i] = static_cast<std::uint8_t>((high << 4) | low);
  }
  return true;
}

std::string hmac_key_id(const std::vector<std::uint8_t>& key) {
  Sha256 hasher;
  if (!key.empty()) hasher.update(key.data(), key.size());
  return "hmac-" + hasher.hex_digest().substr(0, 16);
}

std::string rsa_key_id(const std::vector<std::uint8_t>& spki_der) {
  Sha256 hasher;
  if (!spki_der.empty()) hasher.update(spki_der.data(), spki_der.size());
  return "rsa-" + hasher.hex_digest().substr(0, 16);
}

bool SignatureEnvelope::to_text(std::string& out, std::string& error) const {
  out.clear();
  error.clear();
  if (!validate_envelope_fields(*this, error)) return false;
  CanonicalWriter writer(kSignatureHeader);
  writer.add("format_version", format_version);
  writer.add("algorithm", algorithm);
  writer.add("key_id", key_id);
  writer.add("payload_sha256", payload_sha256);
  writer.add("payload_size", std::to_string(payload_size));
  writer.add("signature", signature_hex);
  if (!writer.ok()) {
    error = "signature envelope exceeds canonical document bounds";
    return false;
  }
  out = writer.finish();
  return true;
}

bool SignatureEnvelope::parse(std::string_view text, SignatureEnvelope& out,
                              std::string& error) {
  out = SignatureEnvelope{};
  error.clear();
  static const std::set<std::string> kAllowed = {
      "format_version", "algorithm",   "key_id",
      "payload_sha256", "payload_size", "signature",
  };
  CanonicalObject object;
  if (!object.parse(text, std::string(kSignatureHeader), kAllowed, error)) {
    return false;
  }
  std::string size_text;
  if (!object.required("format_version", out.format_version, error) ||
      !object.required("algorithm", out.algorithm, error) ||
      !object.required("key_id", out.key_id, error) ||
      !object.required("payload_sha256", out.payload_sha256, error) ||
      !object.required("payload_size", size_text, error) ||
      !object.required("signature", out.signature_hex, error)) {
    return false;
  }
  if (!canonical_uint(size_text, out.payload_size)) {
    error = "non-canonical payload size in signature envelope";
    return false;
  }
  std::string canonical;
  SignatureEnvelope normalized = out;
  if (!normalized.to_text(canonical, error)) return false;
  if (canonical != object.canonical_text()) {
    if (error.empty()) error = "signature envelope is not canonical";
    return false;
  }
  return true;
}

bool SignatureEnvelope::content_digest(FileDigest& out,
                                       std::string& error) const {
  std::string text;
  if (!to_text(text, error)) return false;
  return digest_bytes(text, out);
}

bool TrustStore::to_text(std::string& out, std::string& error) const {
  out.clear();
  error.clear();
  if (format_version != "1") {
    error = "unsupported trust store format version";
    return false;
  }
  std::vector<TrustKey> sorted = keys;
  std::sort(sorted.begin(), sorted.end(),
            [](const TrustKey& a, const TrustKey& b) {
              return a.key_id < b.key_id;
            });
  for (std::size_t i = 1; i < sorted.size(); ++i) {
    if (sorted[i - 1].key_id == sorted[i].key_id) {
      error = "duplicate key identifier in trust store";
      return false;
    }
  }
  CanonicalWriter writer(kTrustStoreHeader);
  writer.add("format_version", format_version);
  for (const auto& key : sorted) {
    if (key.algorithm != kHmacSha256V1 && key.algorithm != kRsaPssSha256V1) {
      error = "unsupported trust store key algorithm";
      return false;
    }
    if (!valid_key_id_shape(key.key_id, key.algorithm)) {
      error = "trust store key identifier has the wrong shape";
      return false;
    }
    if (key.state != "active" && key.state != "revoked") {
      error = "trust store key state must be active or revoked";
      return false;
    }
    std::string material_hex;
    if (key.algorithm == kHmacSha256V1) {
      if (!key.material.empty()) {
        error = "trust store must not contain HMAC secret material";
        return false;
      }
    } else {
      if (key.material.empty() || key.material.size() > 8192) {
        error = "RSA trust key requires bounded DER public key material";
        return false;
      }
      material_hex = bytes_to_hex(key.material);
      if (rsa_key_id(key.material) != key.key_id) {
        error = "RSA trust key identifier does not match its public key";
        return false;
      }
    }
    writer.add_encoded(
        "key", join_components({key.key_id, key.algorithm, key.state,
                                material_hex}));
  }
  if (!writer.ok()) {
    error = "trust store exceeds canonical document bounds";
    return false;
  }
  out = writer.finish();
  return true;
}

bool TrustStore::parse(std::string_view text, TrustStore& out,
                       std::string& error) {
  out = TrustStore{};
  error.clear();
  static const std::set<std::string> kAllowed = {"format_version", "key"};
  CanonicalObject object;
  if (!object.parse(text, std::string(kTrustStoreHeader), kAllowed, error)) {
    return false;
  }
  if (!object.required("format_version", out.format_version, error)) {
    return false;
  }
  std::vector<std::string> entries;
  if (!object.list_encoded("key", entries, error)) return false;
  for (const auto& entry : entries) {
    std::vector<std::string> parts;
    if (!split_components(entry, parts, error) || parts.size() != 4) {
      error = error.empty() ? "malformed trust store key entry" : error;
      return false;
    }
    TrustKey key;
    key.key_id = parts[0];
    key.algorithm = parts[1];
    key.state = parts[2];
    if (key.algorithm == kHmacSha256V1) {
      if (!parts[3].empty()) {
        error = "trust store must not contain HMAC secret material";
        return false;
      }
    } else if (key.algorithm == kRsaPssSha256V1) {
      if (parts[3].empty() || !hex_to_bytes(parts[3], key.material) ||
          key.material.size() > 8192) {
        error = "malformed RSA public key material in trust store";
        return false;
      }
    } else {
      error = "unsupported trust store key algorithm";
      return false;
    }
    out.keys.push_back(std::move(key));
  }
  std::string canonical;
  TrustStore normalized = out;
  if (!normalized.to_text(canonical, error)) return false;
  if (canonical != object.canonical_text()) {
    if (error.empty()) error = "trust store is not canonical";
    return false;
  }
  return true;
}

const TrustKey* TrustStore::find(std::string_view key_id) const {
  for (const auto& key : keys) {
    if (key.key_id == key_id) return &key;
  }
  return nullptr;
}

bool sign_hmac_sha256(const std::vector<std::uint8_t>& key,
                      std::string_view payload, SignatureEnvelope& out,
                      std::string& error) {
  out = SignatureEnvelope{};
  error.clear();
  if (key.size() < 16 || key.size() > 64) {
    error = "HMAC signing key must be 16..64 bytes";
    return false;
  }
  std::uint8_t mac[32] = {};
  const int32_t status = nrq_crypto_hmac_sha256(
      key.data(), key.size(),
      reinterpret_cast<const std::uint8_t*>(payload.data()), payload.size(),
      mac);
  if (status != NRQ_CRYPTO_OK) {
    error = "S4 provider HMAC-SHA256 failed with status " +
            std::to_string(status);
    return false;
  }
  FileDigest payload_digest;
  if (!digest_bytes(payload, payload_digest)) {
    error = "cannot hash signature payload";
    return false;
  }
  std::vector<std::uint8_t> mac_bytes(mac, mac + 32);
  out.format_version = "1";
  out.algorithm = std::string(kHmacSha256V1);
  out.key_id = hmac_key_id(key);
  out.payload_sha256 = payload_digest.sha256;
  out.payload_size = payload_digest.size_bytes;
  out.signature_hex = bytes_to_hex(mac_bytes);
  std::string text;
  if (!out.to_text(text, error)) return false;
  return true;
}

bool verify_rsa_pss_sha256(const std::vector<std::uint8_t>& spki_der,
                           std::string_view payload,
                           const std::vector<std::uint8_t>& signature,
                           std::string& error) {
  error.clear();
  if (spki_der.empty() || signature.empty()) {
    error = "RSA-PSS verification requires a public key and signature";
    return false;
  }
  const int32_t status = nrq_crypto_verify_rsa_pss_sha256(
      spki_der.data(), spki_der.size(),
      reinterpret_cast<const std::uint8_t*>(payload.data()), payload.size(),
      signature.data(), signature.size());
  if (status == NRQ_CRYPTO_OK) return true;
  if (status == NRQ_CRYPTO_ERR_VERIFY) {
    error = "RSA-PSS signature verification failed";
  } else if (status == NRQ_CRYPTO_ERR_UNSUPPORTED) {
    error = "RSA-PSS verification is unsupported by the active S4 provider";
  } else {
    error = "RSA-PSS verification rejected input with status " +
            std::to_string(status);
  }
  return false;
}

bool verify_signature(const SignatureEnvelope& envelope, std::string_view payload,
                      const TrustStore& trust_store,
                      const std::vector<std::uint8_t>* hmac_key,
                      std::string& error) {
  error.clear();
  if (!validate_envelope_fields(envelope, error)) return false;
  FileDigest payload_digest;
  if (!digest_bytes(payload, payload_digest)) {
    error = "cannot hash signature payload";
    return false;
  }
  if (!constant_time_equal(payload_digest.sha256, envelope.payload_sha256) ||
      payload_digest.size_bytes != envelope.payload_size) {
    error = "signed payload digest does not match the envelope";
    return false;
  }
  const TrustKey* trusted = trust_store.find(envelope.key_id);
  if (trusted == nullptr) {
    error = "signing key is not present in the trust store";
    return false;
  }
  if (trusted->algorithm != envelope.algorithm) {
    error = "trust store algorithm does not match the signature envelope";
    return false;
  }
  if (trusted->state != "active") {
    error = "signing key is revoked";
    return false;
  }
  if (envelope.algorithm == kHmacSha256V1) {
    if (hmac_key == nullptr) {
      error = "HMAC verification requires the shared key material";
      return false;
    }
    if (hmac_key->size() < 16 || hmac_key->size() > 64) {
      error = "HMAC verification key must be 16..64 bytes";
      return false;
    }
    if (hmac_key_id(*hmac_key) != envelope.key_id) {
      error = "supplied HMAC key does not match the envelope key identifier";
      return false;
    }
    std::uint8_t mac[32] = {};
    const int32_t status = nrq_crypto_hmac_sha256(
        hmac_key->data(), hmac_key->size(),
        reinterpret_cast<const std::uint8_t*>(payload.data()), payload.size(),
        mac);
    if (status != NRQ_CRYPTO_OK) {
      error = "S4 provider HMAC-SHA256 failed with status " +
              std::to_string(status);
      return false;
    }
    const std::string computed =
        bytes_to_hex(std::vector<std::uint8_t>(mac, mac + 32));
    if (!constant_time_equal(computed, envelope.signature_hex)) {
      error = "HMAC signature does not match the payload";
      return false;
    }
    return true;
  }
  if (envelope.algorithm == kRsaPssSha256V1) {
    if (trusted->material.empty() ||
        rsa_key_id(trusted->material) != trusted->key_id) {
      error = "trusted RSA key material is malformed";
      return false;
    }
    std::vector<std::uint8_t> signature;
    if (!hex_to_bytes(envelope.signature_hex, signature)) {
      error = "signature hex is malformed";
      return false;
    }
    return verify_rsa_pss_sha256(trusted->material, payload, signature, error);
  }
  error = "unsupported signature algorithm";
  return false;
}

}  // namespace nirq::supplychain
