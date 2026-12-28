#include "nirqoba/NVE/ProofCache.h"

#include "nirqoba/NVE/ProofChecker.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <queue>
#include <set>
#include <sstream>
#include <unordered_map>
#include <utility>

namespace nirq::nve::proof {
namespace {

constexpr std::string_view kCacheFormatHeader = "NVE-PROOF-CACHE-V1";
constexpr std::string_view kDepFingerprintDomain = "NVE-DEP-FP-V1";
constexpr std::string_view kCacheKeyDomain = "NVE-CACHE-KEY-V1";
constexpr std::string_view kCacheEntryDomain = "NVE-CACHE-ENTRY-V1";
constexpr std::string_view kCacheProofFormatVersion = "NVE-PROOF-V1";
constexpr std::size_t kMaxCacheSerializedBytes = 4 * 1024 * 1024;
constexpr std::size_t kMaxCacheEntries = 4096;

void append_length_prefixed(std::string& out, std::string_view field) {
    out.append(std::to_string(field.size()));
    out.push_back(':');
    out.append(field);
    out.push_back('\n');
}

std::string compute_entry_integrity(const ProofCacheKey& key,
                                    ProofStatus status,
                                    const std::string& checker_id) {
    std::string payload;
    append_length_prefixed(payload, kCacheEntryDomain);
    append_length_prefixed(payload, key.digest());
    append_length_prefixed(payload, proof_status_name(status));
    append_length_prefixed(payload, checker_id);
    return sha256_hex(payload);
}

bool keys_equal(const ProofCacheKey& a, const ProofCacheKey& b) {
    return a.obligation_id == b.obligation_id &&
           a.prop_sha256 == b.prop_sha256 &&
           a.cert_sha256 == b.cert_sha256 &&
           a.dep_fingerprint_sha256 == b.dep_fingerprint_sha256 &&
           a.format_version == b.format_version;
}

bool is_cacheable_status(ProofStatus status) {
    return status != ProofStatus::InvalidCertificate &&
           status != ProofStatus::ResourceLimit;
}

bool is_sha256_hex(std::string_view value) {
    if (value.size() != 64) {
        return false;
    }
    for (char ch : value) {
        if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) {
            return false;
        }
    }
    return true;
}

bool is_valid_cache_key(const ProofCacheKey& key) {
    if (key.obligation_id.empty() || key.obligation_id.size() > 512) {
        return false;
    }
    if (!is_sha256_hex(key.prop_sha256) || !is_sha256_hex(key.cert_sha256) ||
        !is_sha256_hex(key.dep_fingerprint_sha256)) {
        return false;
    }
    return key.format_version == kCacheProofFormatVersion;
}

std::string escape_value(std::string_view value) {
    std::string out;
    out.reserve(value.size());
    for (char c : value) {
        switch (c) {
            case '\\': out.append("\\\\"); break;
            case '\n': out.append("\\n"); break;
            case '\r': out.append("\\r"); break;
            case '\t': out.append("\\t"); break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

bool unescape_value(std::string_view input, std::string& out) {
    out.clear();
    out.reserve(input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        char c = input[i];
        if (c == '\\') {
            if (i + 1 >= input.size()) {
                return false;
            }
            char next = input[++i];
            switch (next) {
                case '\\': out.push_back('\\'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                default: return false;
            }
        } else {
            out.push_back(c);
        }
    }
    return true;
}

bool parse_size_t(std::string_view text, std::size_t& out) {
    if (text.empty()) {
        return false;
    }
    if (text.size() > 1 && text[0] == '0') {
        return false;
    }
    std::size_t value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') {
            return false;
        }
        std::size_t digit = static_cast<std::size_t>(c - '0');
        if (value > (std::numeric_limits<std::size_t>::max() - digit) / 10) {
            return false;
        }
        value = value * 10 + digit;
    }
    out = value;
    return true;
}

std::vector<std::string_view> split_lines(std::string_view input) {
    std::vector<std::string_view> lines;
    std::size_t start = 0;
    while (start <= input.size()) {
        std::size_t pos = input.find('\n', start);
        if (pos == std::string_view::npos) {
            std::string_view line = input.substr(start);
            if (!line.empty() && line.back() == '\r') {
                line.remove_suffix(1);
            }
            if (!line.empty()) {
                lines.push_back(line);
            }
            break;
        }
        std::string_view line = input.substr(start, pos - start);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        lines.push_back(line);
        start = pos + 1;
    }
    return lines;
}

} // namespace

// ---------------------------------------------------------------------------
// DependencyGraph
// ---------------------------------------------------------------------------

void DependencyGraph::upsert(DependencyNode node) {
    if (node.id.empty()) {
        return;
    }
    std::sort(node.depends_on.begin(), node.depends_on.end());
    node.depends_on.erase(std::unique(node.depends_on.begin(), node.depends_on.end()),
                          node.depends_on.end());
    nodes_[node.id] = std::move(node);
}

bool DependencyGraph::remove(const std::string& id) {
    return nodes_.erase(id) > 0;
}

bool DependencyGraph::has(const std::string& id) const {
    return nodes_.find(id) != nodes_.end();
}

const DependencyNode* DependencyGraph::get(const std::string& id) const {
    auto it = nodes_.find(id);
    if (it == nodes_.end()) {
        return nullptr;
    }
    return &it->second;
}

bool DependencyGraph::has_cycle(std::vector<std::string>& cycle_path) const {
    cycle_path.clear();

    // 0 = white (unvisited), 1 = gray (on active stack), 2 = black (done).
    // Iterative DFS keeps stack usage bounded on adversarial dependency chains.
    std::unordered_map<std::string, std::uint8_t> color;
    color.reserve(nodes_.size());
    struct Frame {
        const DependencyNode* node = nullptr;
        std::size_t next_dependency = 0;
    };
    std::vector<std::string> stack;
    std::vector<Frame> frames;

    for (const auto& [root_id, root_node] : nodes_) {
        auto root_color_it = color.find(root_id);
        if (root_color_it != color.end() && root_color_it->second != 0) {
            continue;
        }
        color[root_id] = 1;
        stack.push_back(root_id);
        frames.push_back(Frame{&root_node, 0});

        while (!frames.empty()) {
            Frame& frame = frames.back();
            if (frame.next_dependency >= frame.node->depends_on.size()) {
                color[stack.back()] = 2;
                stack.pop_back();
                frames.pop_back();
                continue;
            }
            const std::string& dep = frame.node->depends_on[frame.next_dependency++];
            auto dep_node_it = nodes_.find(dep);
            if (dep_node_it == nodes_.end()) {
                continue;
            }
            auto dep_color_it = color.find(dep);
            const std::uint8_t dep_color =
                dep_color_it == color.end() ? 0 : dep_color_it->second;
            if (dep_color == 1) {
                auto cycle_start = std::find(stack.begin(), stack.end(), dep);
                cycle_path.assign(cycle_start, stack.end());
                cycle_path.push_back(dep);
                return true;
            }
            if (dep_color == 0) {
                color[dep] = 1;
                stack.push_back(dep);
                frames.push_back(Frame{&dep_node_it->second, 0});
            }
        }
    }
    return false;
}

std::vector<std::string> DependencyGraph::transitive_dependents(const std::string& id) const {
    // Build reverse adjacency map: dependency -> list of nodes that depend on it.
    std::unordered_map<std::string, std::vector<std::string>> reverse_adj;
    for (const auto& [node_id, node] : nodes_) {
        for (const std::string& dep : node.depends_on) {
            reverse_adj[dep].push_back(node_id);
        }
    }

    std::set<std::string> affected;
    std::queue<std::string> queue;
    std::set<std::string> visited;
    visited.insert(id);
    queue.push(id);

    while (!queue.empty()) {
        std::string current = std::move(queue.front());
        queue.pop();

        auto it = reverse_adj.find(current);
        if (it == reverse_adj.end()) {
            continue;
        }
        for (const std::string& dependent : it->second) {
            if (visited.insert(dependent).second) {
                affected.insert(dependent);
                queue.push(dependent);
            }
        }
    }

    return std::vector<std::string>(affected.begin(), affected.end());
}

std::string DependencyGraph::dependency_fingerprint(const std::string& id) const {
    std::string payload;
    append_length_prefixed(payload, kDepFingerprintDomain);

    auto root_it = nodes_.find(id);
    if (root_it == nodes_.end()) {
        append_length_prefixed(payload, "missing");
        append_length_prefixed(payload, id);
        return sha256_hex(payload);
    }

    append_length_prefixed(payload, "self");
    append_length_prefixed(payload, id);
    append_length_prefixed(payload, root_it->second.fingerprint_sha256);

    // Collect all transitive dependencies in deterministic sorted order.
    std::set<std::string> transitive_deps;
    std::queue<std::string> queue;
    std::set<std::string> visited;
    visited.insert(id);
    for (const std::string& dep : root_it->second.depends_on) {
        if (visited.insert(dep).second) {
            transitive_deps.insert(dep);
            queue.push(dep);
        }
    }

    while (!queue.empty()) {
        std::string current = std::move(queue.front());
        queue.pop();

        auto it = nodes_.find(current);
        if (it == nodes_.end()) {
            continue;
        }
        for (const std::string& dep : it->second.depends_on) {
            if (visited.insert(dep).second) {
                transitive_deps.insert(dep);
                queue.push(dep);
            }
        }
    }

    for (const std::string& dep_id : transitive_deps) {
        auto it = nodes_.find(dep_id);
        if (it == nodes_.end()) {
            append_length_prefixed(payload, "missing-dep");
            append_length_prefixed(payload, dep_id);
        } else {
            append_length_prefixed(payload, "dep");
            append_length_prefixed(payload, dep_id);
            append_length_prefixed(payload, it->second.fingerprint_sha256);
        }
    }

    return sha256_hex(payload);
}

// ---------------------------------------------------------------------------
// ProofCacheKey
// ---------------------------------------------------------------------------

std::string ProofCacheKey::digest() const {
    std::string payload;
    append_length_prefixed(payload, kCacheKeyDomain);
    append_length_prefixed(payload, obligation_id);
    append_length_prefixed(payload, prop_sha256);
    append_length_prefixed(payload, cert_sha256);
    append_length_prefixed(payload, dep_fingerprint_sha256);
    append_length_prefixed(payload, format_version);
    return sha256_hex(payload);
}

// ---------------------------------------------------------------------------
// ProofCache
// ---------------------------------------------------------------------------

void ProofCache::store(const ProofCacheKey& key, ProofStatus status, const std::string& checker_id) {
    // Store only entries keyed by complete content digests and produced by the
    // known independent kernel; everything else is ignored fail-closed.
    if (!is_valid_cache_key(key)) {
        return;
    }
    if (!is_cacheable_status(status)) {
        return;
    }
    if (checker_id != ProofChecker::kCheckerId) {
        return;
    }

    ProofCacheEntry entry;
    entry.key = key;
    entry.status = status;
    entry.checker_id = checker_id;
    entry.entry_integrity_sha256 = compute_entry_integrity(key, status, checker_id);
    entries_[key.obligation_id] = std::move(entry);
}

bool ProofCache::lookup(const ProofCacheKey& key,
                        ProofStatus& out_status,
                        bool strict_recheck) const {
    if (strict_recheck || !is_valid_cache_key(key)) {
        return false;
    }

    auto it = entries_.find(key.obligation_id);
    if (it == entries_.end()) {
        return false;
    }

    const ProofCacheEntry& entry = it->second;
    if (!is_cacheable_status(entry.status)) {
        return false;
    }
    if (entry.checker_id != ProofChecker::kCheckerId) {
        return false;
    }
    if (entry.key.format_version != key.format_version) {
        return false;
    }
    if (!keys_equal(entry.key, key)) {
        return false;
    }
    if (!constant_time_equal(entry.key.digest(), key.digest())) {
        return false;
    }

    const std::string expected_integrity =
        compute_entry_integrity(entry.key, entry.status, entry.checker_id);
    if (!constant_time_equal(expected_integrity, entry.entry_integrity_sha256)) {
        return false;
    }

    out_status = entry.status;
    return true;
}

std::size_t ProofCache::invalidate_with_dependents(const DependencyGraph& graph,
                                                   const std::string& changed_id) {
    std::size_t removed = 0;
    removed += entries_.erase(changed_id);
    for (const std::string& dep_id : graph.transitive_dependents(changed_id)) {
        removed += entries_.erase(dep_id);
    }
    return removed;
}

std::string ProofCache::serialize() const {
    std::ostringstream out;
    out << kCacheFormatHeader << '\n';
    out << "entry_count=" << entries_.size() << '\n';

    for (const auto& [id, entry] : entries_) {
        out << "ENTRY\n";
        out << "obligation_id=" << escape_value(entry.key.obligation_id) << '\n';
        out << "prop_sha256=" << escape_value(entry.key.prop_sha256) << '\n';
        out << "cert_sha256=" << escape_value(entry.key.cert_sha256) << '\n';
        out << "dep_fingerprint_sha256=" << escape_value(entry.key.dep_fingerprint_sha256) << '\n';
        out << "format_version=" << escape_value(entry.key.format_version) << '\n';
        out << "status=" << proof_status_name(entry.status) << '\n';
        out << "checker_id=" << escape_value(entry.checker_id) << '\n';
        out << "entry_integrity_sha256=" << escape_value(entry.entry_integrity_sha256) << '\n';
        out << "END\n";
    }

    return out.str();
}

bool ProofCache::deserialize(std::string_view input, std::string& error) {
    error.clear();
    if (input.size() > kMaxCacheSerializedBytes) {
        error = "proof cache: serialized cache exceeds size limit";
        return false;
    }
    const auto lines = split_lines(input);
    if (lines.size() < 2) {
        error = "proof cache: truncated header";
        return false;
    }

    if (lines[0] != kCacheFormatHeader) {
        error = "proof cache: unsupported or invalid format header";
        return false;
    }

    constexpr std::string_view kCountPrefix = "entry_count=";
    if (lines[1].substr(0, kCountPrefix.size()) != kCountPrefix) {
        error = "proof cache: missing entry_count field";
        return false;
    }

    std::size_t expected_count = 0;
    if (!parse_size_t(lines[1].substr(kCountPrefix.size()), expected_count)) {
        error = "proof cache: invalid entry_count value";
        return false;
    }
    if (expected_count > kMaxCacheEntries) {
        error = "proof cache: entry_count exceeds cache limit";
        return false;
    }

    std::map<std::string, ProofCacheEntry> parsed;
    std::size_t idx = 2;

    while (idx < lines.size()) {
        if (lines[idx] != "ENTRY") {
            error = "proof cache: expected ENTRY marker";
            return false;
        }
        ++idx;

        ProofCacheEntry entry;
        std::string status_text;
        bool has_obligation_id = false;
        bool has_prop_sha256 = false;
        bool has_cert_sha256 = false;
        bool has_dep_fp = false;
        bool has_format_version = false;
        bool has_status = false;
        bool has_checker_id = false;
        bool has_integrity = false;
        bool saw_end = false;

        while (idx < lines.size()) {
            std::string_view line = lines[idx++];
            if (line == "END") {
                saw_end = true;
                break;
            }

            std::size_t eq = line.find('=');
            if (eq == std::string_view::npos) {
                error = "proof cache: malformed key=value line";
                return false;
            }

            std::string_view field = line.substr(0, eq);
            std::string_view raw_value = line.substr(eq + 1);
            std::string value;
            if (!unescape_value(raw_value, value)) {
                error = "proof cache: invalid escape sequence";
                return false;
            }

            if (field == "obligation_id") {
                if (has_obligation_id) {
                    error = "proof cache: duplicate obligation_id field";
                    return false;
                }
                has_obligation_id = true;
                entry.key.obligation_id = std::move(value);
            } else if (field == "prop_sha256") {
                if (has_prop_sha256) {
                    error = "proof cache: duplicate prop_sha256 field";
                    return false;
                }
                has_prop_sha256 = true;
                entry.key.prop_sha256 = std::move(value);
            } else if (field == "cert_sha256") {
                if (has_cert_sha256) {
                    error = "proof cache: duplicate cert_sha256 field";
                    return false;
                }
                has_cert_sha256 = true;
                entry.key.cert_sha256 = std::move(value);
            } else if (field == "dep_fingerprint_sha256") {
                if (has_dep_fp) {
                    error = "proof cache: duplicate dep_fingerprint_sha256 field";
                    return false;
                }
                has_dep_fp = true;
                entry.key.dep_fingerprint_sha256 = std::move(value);
            } else if (field == "format_version") {
                if (has_format_version) {
                    error = "proof cache: duplicate format_version field";
                    return false;
                }
                has_format_version = true;
                entry.key.format_version = std::move(value);
            } else if (field == "status") {
                if (has_status) {
                    error = "proof cache: duplicate status field";
                    return false;
                }
                has_status = true;
                status_text = std::move(value);
            } else if (field == "checker_id") {
                if (has_checker_id) {
                    error = "proof cache: duplicate checker_id field";
                    return false;
                }
                has_checker_id = true;
                entry.checker_id = std::move(value);
            } else if (field == "entry_integrity_sha256") {
                if (has_integrity) {
                    error = "proof cache: duplicate entry_integrity_sha256 field";
                    return false;
                }
                has_integrity = true;
                entry.entry_integrity_sha256 = std::move(value);
            } else {
                error = "proof cache: unknown entry field";
                return false;
            }
        }

        if (!saw_end) {
            error = "proof cache: unterminated ENTRY block";
            return false;
        }
        if (!has_obligation_id || !has_prop_sha256 || !has_cert_sha256 || !has_dep_fp ||
            !has_format_version || !has_status || !has_checker_id || !has_integrity) {
            error = "proof cache: incomplete ENTRY block";
            return false;
        }
        if (!is_valid_cache_key(entry.key)) {
            error = "proof cache: invalid key or digest field in entry";
            return false;
        }
        if (entry.checker_id != ProofChecker::kCheckerId) {
            error = "proof cache: unknown checker_id in entry";
            return false;
        }
        if (!parse_proof_status(status_text, entry.status)) {
            error = "proof cache: invalid proof status";
            return false;
        }
        if (!is_cacheable_status(entry.status)) {
            error = "proof cache: non-cacheable status in cache entry";
            return false;
        }

        const std::string expected_integrity =
            compute_entry_integrity(entry.key, entry.status, entry.checker_id);
        if (!constant_time_equal(expected_integrity, entry.entry_integrity_sha256)) {
            error = "proof cache: entry integrity check failed for '" +
                    entry.key.obligation_id + "'";
            return false;
        }

        if (parsed.find(entry.key.obligation_id) != parsed.end()) {
            error = "proof cache: duplicate entry for '" + entry.key.obligation_id + "'";
            return false;
        }

        std::string key_id = entry.key.obligation_id;
        parsed.emplace(std::move(key_id), std::move(entry));
    }

    if (parsed.size() != expected_count) {
        error = "proof cache: entry_count mismatch";
        return false;
    }

    entries_ = std::move(parsed);
    return true;
}

std::size_t ProofCache::size() const {
    return entries_.size();
}

void ProofCache::clear() {
    entries_.clear();
}

} // namespace nirq::nve::proof
