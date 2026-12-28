#pragma once

#include "nirqoba/NVE/ProofCrypto.h"
#include "nirqoba/NVE/ProofIR.h"

#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace nirq::nve::proof {

struct DependencyNode {
    std::string id;
    std::string fingerprint_sha256; // Hash of declaration/spec/proposition.
    std::vector<std::string> depends_on;
};

class DependencyGraph {
public:
    void upsert(DependencyNode node);
    bool remove(const std::string& id);
    bool has(const std::string& id) const;
    const DependencyNode* get(const std::string& id) const;

    // DFS 3-color cycle detection. On cycle, populates `cycle_path` with the
    // cycle nodes (closing on the repeated node) and returns true.
    bool has_cycle(std::vector<std::string>& cycle_path) const;

    // Returns all nodes affected when `id` changes, sorted deterministically.
    std::vector<std::string> transitive_dependents(const std::string& id) const;

    // Deterministic SHA-256 over the node's own fingerprint and sorted
    // transitive dependency fingerprints.
    std::string dependency_fingerprint(const std::string& id) const;

private:
    std::map<std::string, DependencyNode> nodes_;
};

struct ProofCacheKey {
    std::string obligation_id;
    std::string prop_sha256;
    std::string cert_sha256;
    std::string dep_fingerprint_sha256;
    std::string format_version = "NVE-PROOF-V1";

    // Canonical SHA-256 over all key fields.
    std::string digest() const;
};

struct ProofCacheEntry {
    ProofCacheKey key;
    ProofStatus status = ProofStatus::Unproven;
    std::string checker_id;
    std::string entry_integrity_sha256; // SHA-256 over key digest + status + checker_id.
};

class ProofCache {
public:
    // Stores a verified cache entry. Never stores InvalidCertificate or
    // ResourceLimit as valid entries.
    void store(const ProofCacheKey& key, ProofStatus status, const std::string& checker_id);

    // Returns false on miss, version mismatch, key mismatch, integrity
    // tampering, or when strict_recheck == true.
    bool lookup(const ProofCacheKey& key, ProofStatus& out_status, bool strict_recheck = false) const;

    // Invalidates `changed_id` and all transitive dependents while preserving
    // unaffected valid entries. Returns the number of entries removed.
    std::size_t invalidate_with_dependents(const DependencyGraph& graph, const std::string& changed_id);

    std::string serialize() const;

    // Validates every entry's entry_integrity_sha256 and rejects corrupt,
    // malformed, or duplicate entries without mutating existing state.
    bool deserialize(std::string_view input, std::string& error);

    std::size_t size() const;
    void clear();

private:
    std::map<std::string, ProofCacheEntry> entries_;
};

} // namespace nirq::nve::proof
