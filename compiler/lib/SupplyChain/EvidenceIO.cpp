#include "nirqoba/SupplyChain/EvidenceIO.h"

#include <atomic>
#include <system_error>

#include "nirqoba/SupplyChain/Digest.h"

namespace nirq::supplychain {
namespace {

void wipe_secret_string(std::string& secret) {
  if (!secret.empty()) {
    volatile char* bytes = secret.data();
    for (std::size_t i = 0; i < secret.size(); ++i) bytes[i] = 0;
    std::atomic_thread_fence(std::memory_order_seq_cst);
  }
  secret.clear();
}

bool read_document(const std::filesystem::path& path, std::size_t max_bytes,
                   std::string& out, std::string& error, const char* label) {
  out.clear();
  error.clear();
  if (!read_bounded_file(path, max_bytes, out, error)) {
    if (error.empty()) {
      error = std::string(label) + " could not be read";
    }
    return false;
  }
  return true;
}

}  // namespace

bool load_policy_document(const std::filesystem::path& path,
                          SupplyChainPolicy& out, std::string& error) {
  std::string text;
  if (!read_document(path, kMaxPolicyDocumentBytes, text, error, "policy")) {
    return false;
  }
  std::string parse_error;
  if (!SupplyChainPolicy::parse(text, out, parse_error)) {
    error = "invalid policy '" + path.string() + "': " + parse_error;
    return false;
  }
  return true;
}

bool load_trust_store_document(const std::filesystem::path& path,
                               TrustStore& out, std::string& error) {
  std::string text;
  if (!read_document(path, kMaxTrustStoreBytes, text, error, "trust store")) {
    return false;
  }
  std::string parse_error;
  if (!TrustStore::parse(text, out, parse_error)) {
    error = "invalid trust store '" + path.string() + "': " + parse_error;
    return false;
  }
  return true;
}

bool load_signature_document(const std::filesystem::path& path,
                             SignatureEnvelope& out, std::string& error) {
  std::string text;
  if (!read_document(path, kMaxSignatureDocumentBytes, text, error,
                     "signature")) {
    return false;
  }
  std::string parse_error;
  if (!SignatureEnvelope::parse(text, out, parse_error)) {
    error = "invalid signature '" + path.string() + "': " + parse_error;
    return false;
  }
  return true;
}

bool load_hmac_key_document(const std::filesystem::path& path,
                            std::vector<std::uint8_t>& out,
                            std::string& error) {
  out.clear();
  error.clear();
  std::string bytes;
  if (!read_bounded_file(path, kMaxHmacKeyBytes, bytes, error)) {
    // A failed read may still have filled the buffer with key bytes; wipe it
    // and never include any of it in the error text.
    wipe_secret_string(bytes);
    if (error.empty()) {
      error = "HMAC key file '" + path.string() + "' could not be read";
    }
    return false;
  }
  if (bytes.size() < kMinHmacKeyBytes || bytes.size() > kMaxHmacKeyBytes) {
    wipe_secret_string(bytes);
    error = "HMAC key file '" + path.string() +
            "' must contain 16..64 bytes";
    return false;
  }
  try {
    out.assign(bytes.begin(), bytes.end());
  } catch (...) {
    wipe_secret_string(bytes);
    out.clear();
    error = "HMAC key file '" + path.string() + "' could not be loaded";
    return false;
  }
  wipe_secret_string(bytes);
  return true;
}

bool load_provenance_document(const std::filesystem::path& path,
                              BuildProvenance& out, std::string& raw_text,
                              std::string& error) {
  if (!read_document(path, kMaxProvenanceDocumentBytes, raw_text, error,
                     "provenance")) {
    return false;
  }
  std::string parse_error;
  if (!BuildProvenance::parse(raw_text, out, parse_error)) {
    error = "invalid provenance '" + path.string() + "': " + parse_error;
    return false;
  }
  return true;
}

bool load_attestation_document(const std::filesystem::path& path,
                               Attestation& out, std::string& raw_text,
                               std::string& error) {
  if (!read_document(path, kMaxAttestationDocumentBytes, raw_text, error,
                     "attestation")) {
    return false;
  }
  std::string parse_error;
  if (!Attestation::parse(raw_text, out, parse_error)) {
    error = "invalid attestation '" + path.string() + "': " + parse_error;
    return false;
  }
  return true;
}

bool load_lockfile_document(const std::filesystem::path& path, Lockfile& out,
                            std::string& error) {
  std::string text;
  if (!read_document(path, kMaxLockfileDocumentBytes, text, error,
                     "lockfile")) {
    return false;
  }
  std::string parse_error;
  if (!Lockfile::parse(text, out, parse_error)) {
    error = "invalid lockfile '" + path.string() + "': " + parse_error;
    return false;
  }
  return true;
}

bool load_rollback_document(const std::filesystem::path& path,
                            RollbackState& out, std::string& error) {
  std::string text;
  if (!read_document(path, kMaxRollbackDocumentBytes, text, error,
                     "rollback state")) {
    return false;
  }
  std::string parse_error;
  if (!RollbackState::parse(text, out, parse_error)) {
    error = "invalid rollback state '" + path.string() + "': " + parse_error;
    return false;
  }
  return true;
}

}  // namespace nirq::supplychain
