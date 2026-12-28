#include "nirqoba/NVE/ProofSerializer.h"

#include "nirqoba/NVE/ProofCrypto.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <unordered_set>
#include <utility>
#include <vector>

namespace nirq::nve::proof {
namespace {

constexpr std::string_view kObligationHeader = "NVE-OBLIGATION-V1";
constexpr std::string_view kObligationFooter = "END-OBLIGATION";
constexpr std::string_view kCertEndSteps = "END-STEPS";
constexpr std::string_view kIntegrityPrefix = "integrity_sha256=";
constexpr std::string_view kBundleHeader = "NVE-PROOF-BUNDLE-V1\n---OBLIGATION---\n";
constexpr std::string_view kBundleCertSep = "---CERTIFICATE---\n";
constexpr std::string_view kBundleFooter = "---END-BUNDLE---\n";

bool is_unreserved(unsigned char ch) {
    return (ch >= 'A' && ch <= 'Z') ||
           (ch >= 'a' && ch <= 'z') ||
           (ch >= '0' && ch <= '9') ||
           ch == '_' || ch == '.' || ch == '-';
}

// Canonical NVE-PROOF-V1 percent escapes use uppercase hex digits only.
int upper_hex_digit_value(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'A' && ch <= 'F') {
        return 10 + (ch - 'A');
    }
    return -1;
}

bool is_valid_utf8(std::string_view s) {
    std::size_t i = 0;
    while (i < s.size()) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80u) {
            ++i;
            continue;
        }
        std::size_t continuation_count = 0;
        std::uint32_t codepoint = 0;
        if ((c & 0xE0u) == 0xC0u) {
            if (c < 0xC2u) {
                return false;
            }
            continuation_count = 1;
            codepoint = c & 0x1Fu;
        } else if ((c & 0xF0u) == 0xE0u) {
            continuation_count = 2;
            codepoint = c & 0x0Fu;
        } else if ((c & 0xF8u) == 0xF0u) {
            if (c > 0xF4u) {
                return false;
            }
            continuation_count = 3;
            codepoint = c & 0x07u;
        } else {
            return false;
        }
        if (i + continuation_count >= s.size()) {
            return false;
        }
        for (std::size_t j = 1; j <= continuation_count; ++j) {
            const unsigned char b = static_cast<unsigned char>(s[i + j]);
            if ((b & 0xC0u) != 0x80u) {
                return false;
            }
            codepoint = (codepoint << 6u) | (b & 0x3Fu);
        }
        if (continuation_count == 2 &&
            (codepoint < 0x800u || (codepoint >= 0xD800u && codepoint <= 0xDFFFu))) {
            return false;
        }
        if (continuation_count == 3 && (codepoint < 0x10000u || codepoint > 0x10FFFFu)) {
            return false;
        }
        i += continuation_count + 1;
    }
    return true;
}

bool is_valid_sha256_hex(std::string_view s) {
    if (s.size() != 64) {
        return false;
    }
    for (char ch : s) {
        const bool is_lower_hex = (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
        if (!is_lower_hex) {
            return false;
        }
    }
    return true;
}

void append_percent_encoded(std::string& out, std::string_view input) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    for (unsigned char ch : input) {
        if (is_unreserved(ch)) {
            out.push_back(static_cast<char>(ch));
        } else {
            out.push_back('%');
            out.push_back(kHex[(ch >> 4u) & 0x0Fu]);
            out.push_back(kHex[ch & 0x0Fu]);
        }
    }
}

bool percent_decode(std::string_view input, std::string& out, std::string& error) {
    out.clear();
    out.reserve(input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        const unsigned char ch = static_cast<unsigned char>(input[i]);
        if (ch == '%') {
            if (i + 2 >= input.size()) {
                error = "truncated percent-escape sequence";
                return false;
            }
            const int hi = upper_hex_digit_value(input[i + 1]);
            const int lo = upper_hex_digit_value(input[i + 2]);
            if (hi < 0 || lo < 0) {
                error = "invalid or lowercase hex digit in percent-escape sequence";
                return false;
            }
            const unsigned char decoded = static_cast<unsigned char>((hi << 4) | lo);
            if (is_unreserved(decoded)) {
                error = "non-canonical percent-encoding of unreserved character";
                return false;
            }
            if (decoded < 0x20u || decoded == 0x7Fu) {
                error = "percent-encoded NUL or control character is not allowed";
                return false;
            }
            out.push_back(static_cast<char>(decoded));
            i += 2;
        } else if (is_unreserved(ch)) {
            out.push_back(static_cast<char>(ch));
        } else {
            error = "unencoded character outside [A-Za-z0-9_.-] in percent-encoded field";
            return false;
        }
    }
    if (!is_valid_utf8(out)) {
        error = "percent-decoded field is not valid UTF-8";
        return false;
    }
    return true;
}

template <typename IntT>
bool parse_int_strict(std::string_view token, IntT& out, std::string& error) {
    if (token.empty()) {
        error = "empty integer token";
        return false;
    }
    if (token[0] == '+' ||
        (token.size() > 1 && (token[0] == '0' || (token[0] == '-' && token[1] == '0')))) {
        error = "non-canonical integer token";
        return false;
    }
    IntT value = 0;
    const char* begin = token.data();
    const char* end = token.data() + token.size();
    const auto [ptr, ec] = std::from_chars(begin, end, value, 10);
    if (ec != std::errc{} || ptr != end) {
        error = "invalid or out-of-range integer token";
        return false;
    }
    out = value;
    return true;
}

void append_proposition_iterative(std::string& out, const Proposition& root) {
    struct Frame {
        const Proposition* node;
        bool closing;
        bool need_space;
    };

    std::vector<Frame> stack;
    stack.push_back(Frame{&root, false, false});

    while (!stack.empty()) {
        const Frame frame = stack.back();
        stack.pop_back();

        if (frame.need_space) {
            out.push_back(' ');
        }
        if (frame.closing) {
            out.push_back(')');
            continue;
        }

        const Proposition& node = *frame.node;
        out.push_back('(');
        out.append(prop_kind_name(node.kind));

        switch (node.kind) {
        case PropKind::BoolConst:
            out.push_back(' ');
            out.append(node.bool_val ? "true" : "false");
            out.push_back(')');
            break;
        case PropKind::IntConst:
            out.push_back(' ');
            out.append(std::to_string(node.int_val));
            out.push_back(')');
            break;
        case PropKind::Var:
            out.push_back(' ');
            append_percent_encoded(out, node.name);
            out.push_back(')');
            break;
        case PropKind::InRange:
            out.push_back(' ');
            append_percent_encoded(out, node.name);
            out.push_back(' ');
            out.append(std::to_string(node.range_lo));
            out.push_back(' ');
            out.append(std::to_string(node.range_hi));
            out.push_back(')');
            break;
        case PropKind::Not:
        case PropKind::And:
        case PropKind::Or:
        case PropKind::Implies:
        case PropKind::Iff:
        case PropKind::Eq:
        case PropKind::Ne:
        case PropKind::Lt:
        case PropKind::Le:
        case PropKind::Gt:
        case PropKind::Ge:
            stack.push_back(Frame{nullptr, true, false});
            for (std::size_t i = node.children.size(); i-- > 0;) {
                stack.push_back(Frame{&node.children[i], false, true});
            }
            break;
        case PropKind::ForAll:
        case PropKind::Exists:
            out.push_back(' ');
            append_percent_encoded(out, node.name);
            stack.push_back(Frame{nullptr, true, false});
            for (std::size_t i = node.children.size(); i-- > 0;) {
                stack.push_back(Frame{&node.children[i], false, true});
            }
            break;
        }
    }
}

std::size_t expected_arity(PropKind kind) {
    switch (kind) {
    case PropKind::BoolConst:
    case PropKind::IntConst:
    case PropKind::Var:
    case PropKind::InRange:
        return 0;
    case PropKind::Not:
    case PropKind::ForAll:
    case PropKind::Exists:
        return 1;
    case PropKind::And:
    case PropKind::Or:
    case PropKind::Implies:
    case PropKind::Iff:
    case PropKind::Eq:
    case PropKind::Ne:
    case PropKind::Lt:
    case PropKind::Le:
    case PropKind::Gt:
    case PropKind::Ge:
        return 2;
    }
    return 0;
}

bool read_until(std::string_view input,
                std::size_t& pos,
                char delim,
                std::string_view& token) {
    const std::size_t idx = input.find(delim, pos);
    if (idx == std::string_view::npos) {
        return false;
    }
    token = input.substr(pos, idx - pos);
    pos = idx;
    return true;
}

ProofStatus deserialize_proposition_status(std::string_view input,
                                           Proposition& out,
                                           std::size_t max_depth,
                                           std::string& error) {
    struct Frame {
        Proposition node;
        std::size_t expected_children = 0;
    };

    if (input.empty()) {
        error = "empty proposition";
        return ProofStatus::InvalidCertificate;
    }
    if (max_depth == 0) {
        error = "proposition exceeds maximum nesting depth";
        return ProofStatus::ResourceLimit;
    }
    const std::size_t depth_limit = std::min(max_depth, Proposition::kHardMaxDepth);

    std::vector<Frame> stack;
    Proposition root;
    bool has_root = false;
    std::size_t pos = 0;

    while (true) {
        if (pos >= input.size() || input[pos] != '(') {
            error = "expected '(' at start of proposition node";
            return ProofStatus::InvalidCertificate;
        }
        ++pos;

        if (stack.size() + 1 > depth_limit) {
            error = "proposition exceeds maximum nesting depth";
            return ProofStatus::ResourceLimit;
        }

        std::string_view kind_token;
        if (!read_until(input, pos, ' ', kind_token)) {
            error = "missing space after proposition kind";
            return ProofStatus::InvalidCertificate;
        }
        ++pos; // consume ' '

        PropKind kind = PropKind::BoolConst;
        if (!parse_prop_kind(kind_token, kind)) {
            error = "unknown proposition kind";
            return ProofStatus::InvalidCertificate;
        }

        const std::size_t arity = expected_arity(kind);
        if (arity > 0) {
            Frame frame;
            frame.node.kind = kind;
            frame.expected_children = arity;
            frame.node.children.reserve(arity);
            if (kind == PropKind::ForAll || kind == PropKind::Exists) {
                std::string_view name_token;
                if (!read_until(input, pos, ' ', name_token)) {
                    error = "missing bound variable name in quantified proposition";
                    return ProofStatus::InvalidCertificate;
                }
                ++pos; // consume ' ' before body
                if (!percent_decode(name_token, frame.node.name, error)) {
                    return ProofStatus::InvalidCertificate;
                }
                if (frame.node.name.empty()) {
                    error = "empty bound variable name in quantified proposition";
                    return ProofStatus::InvalidCertificate;
                }
            }
            stack.push_back(std::move(frame));
            continue;
        }

        // Parse leaf node.
        Proposition leaf;
        leaf.kind = kind;

        switch (kind) {
        case PropKind::BoolConst: {
            std::string_view val_token;
            if (!read_until(input, pos, ')', val_token)) {
                error = "unterminated BoolConst proposition";
                return ProofStatus::InvalidCertificate;
            }
            ++pos; // consume ')'
            if (val_token == "true") {
                leaf.bool_val = true;
            } else if (val_token == "false") {
                leaf.bool_val = false;
            } else {
                error = "invalid boolean literal in BoolConst";
                return ProofStatus::InvalidCertificate;
            }
            break;
        }
        case PropKind::IntConst: {
            std::string_view val_token;
            if (!read_until(input, pos, ')', val_token)) {
                error = "unterminated IntConst proposition";
                return ProofStatus::InvalidCertificate;
            }
            ++pos; // consume ')'
            if (!parse_int_strict(val_token, leaf.int_val, error)) {
                return ProofStatus::InvalidCertificate;
            }
            break;
        }
        case PropKind::Var: {
            std::string_view name_token;
            if (!read_until(input, pos, ')', name_token)) {
                error = "unterminated Var proposition";
                return ProofStatus::InvalidCertificate;
            }
            ++pos; // consume ')'
            if (!percent_decode(name_token, leaf.name, error)) {
                return ProofStatus::InvalidCertificate;
            }
            break;
        }
        case PropKind::InRange: {
            std::string_view name_token;
            std::string_view lo_token;
            std::string_view hi_token;
            if (!read_until(input, pos, ' ', name_token)) {
                error = "missing variable name in InRange proposition";
                return ProofStatus::InvalidCertificate;
            }
            ++pos;
            if (!read_until(input, pos, ' ', lo_token)) {
                error = "missing lower bound in InRange proposition";
                return ProofStatus::InvalidCertificate;
            }
            ++pos;
            if (!read_until(input, pos, ')', hi_token)) {
                error = "unterminated InRange proposition";
                return ProofStatus::InvalidCertificate;
            }
            ++pos;
            if (!percent_decode(name_token, leaf.name, error)) {
                return ProofStatus::InvalidCertificate;
            }
            if (!parse_int_strict(lo_token, leaf.range_lo, error)) {
                return ProofStatus::InvalidCertificate;
            }
            if (!parse_int_strict(hi_token, leaf.range_hi, error)) {
                return ProofStatus::InvalidCertificate;
            }
            break;
        }
        default:
            error = "unexpected non-leaf proposition kind";
            return ProofStatus::InvalidCertificate;
        }

        // Attach completed node and unwind any completed parent frames.
        Proposition completed = std::move(leaf);
        while (!stack.empty()) {
            stack.back().node.children.push_back(std::move(completed));
            if (stack.back().node.children.size() < stack.back().expected_children) {
                break;
            }
            if (pos >= input.size() || input[pos] != ')') {
                error = "expected ')' closing compound proposition";
                return ProofStatus::InvalidCertificate;
            }
            ++pos; // consume ')'
            completed = std::move(stack.back().node);
            stack.pop_back();
        }

        if (stack.empty()) {
            root = std::move(completed);
            has_root = true;
            break;
        }

        if (pos >= input.size() || input[pos] != ' ') {
            error = "expected ' ' before next child proposition";
            return ProofStatus::InvalidCertificate;
        }
        ++pos; // consume ' '
    }

    if (!has_root || pos != input.size()) {
        error = "trailing garbage after proposition";
        return ProofStatus::InvalidCertificate;
    }

    out = std::move(root);
    return ProofStatus::Proven;
}

class LineReader {
public:
    explicit LineReader(std::string_view input) : input_(input) {}

    bool next_line(std::string_view& line, std::string& error) {
        if (pos_ >= input_.size()) {
            error = "unexpected end of input";
            return false;
        }
        const std::size_t nl = input_.find('\n', pos_);
        if (nl == std::string_view::npos) {
            error = "missing trailing newline";
            return false;
        }
        line = input_.substr(pos_, nl - pos_);
        if (line.find('\r') != std::string_view::npos) {
            error = "unexpected carriage return in canonical input";
            return false;
        }
        pos_ = nl + 1;
        return true;
    }

    bool at_end() const { return pos_ == input_.size(); }
    std::size_t remaining() const { return input_.size() - pos_; }

private:
    std::string_view input_;
    std::size_t pos_ = 0;
};

bool expect_key_value(LineReader& reader,
                      std::string_view expected_prefix,
                      std::string_view& value,
                      std::string& error) {
    std::string_view line;
    if (!reader.next_line(line, error)) {
        return false;
    }
    if (line.size() < expected_prefix.size() ||
        line.substr(0, expected_prefix.size()) != expected_prefix) {
        error = "unexpected or missing field key";
        return false;
    }
    value = line.substr(expected_prefix.size());
    return true;
}

bool expect_exact_line(LineReader& reader,
                       std::string_view expected,
                       std::string& error) {
    std::string_view line;
    if (!reader.next_line(line, error)) {
        return false;
    }
    if (line != expected) {
        error = "unexpected marker or format version line";
        return false;
    }
    return true;
}

bool next_space_token(std::string_view line,
                      std::size_t& pos,
                      std::string_view& token) {
    const std::size_t idx = line.find(' ', pos);
    if (idx == std::string_view::npos) {
        return false;
    }
    token = line.substr(pos, idx - pos);
    pos = idx + 1;
    return true;
}

void append_kv_encoded(std::string& out, std::string_view key, std::string_view val) {
    out.append(key);
    out.push_back('=');
    append_percent_encoded(out, val);
    out.push_back('\n');
}

void append_string_list(std::string& out,
                        std::string_view count_key,
                        std::string_view item_key,
                        const std::vector<std::string>& items) {
    out.append(count_key);
    out.push_back('=');
    out.append(std::to_string(items.size()));
    out.push_back('\n');
    for (const std::string& item : items) {
        append_kv_encoded(out, item_key, item);
    }
}

ProofStatus read_string_list(LineReader& reader,
                             std::string_view count_prefix,
                             std::string_view item_prefix,
                             std::size_t max_count,
                             bool enforce_limit,
                             std::vector<std::string>& out,
                             std::string& error) {
    std::string_view count_sv;
    if (!expect_key_value(reader, count_prefix, count_sv, error)) {
        return ProofStatus::InvalidCertificate;
    }
    std::size_t count = 0;
    if (!parse_int_strict(count_sv, count, error)) {
        return ProofStatus::InvalidCertificate;
    }
    if (enforce_limit && count > max_count) {
        error = "list count exceeds configured limit";
        return ProofStatus::ResourceLimit;
    }
    // Never reserve from an untrusted count larger than the remaining bytes
    // can possibly encode as list records.
    if (count > reader.remaining()) {
        error = "list count exceeds remaining input";
        return ProofStatus::InvalidCertificate;
    }
    out.clear();
    out.reserve(count);
    std::unordered_set<std::string> seen_items;
    seen_items.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        std::string_view item_sv;
        if (!expect_key_value(reader, item_prefix, item_sv, error)) {
            return ProofStatus::InvalidCertificate;
        }
        std::string decoded;
        if (!percent_decode(item_sv, decoded, error)) {
            return ProofStatus::InvalidCertificate;
        }
        if (decoded.empty()) {
            error = "empty string list item is not allowed";
            return ProofStatus::InvalidCertificate;
        }
        if (!seen_items.insert(decoded).second) {
            error = "duplicate string list item is not allowed";
            return ProofStatus::InvalidCertificate;
        }
        out.push_back(std::move(decoded));
    }
    return ProofStatus::Proven;
}

ProofStatus deserialize_obligation_status(std::string_view input,
                                          ProofObligation& out,
                                          const CheckerLimits& limits,
                                          std::string& error) {
    if (input.size() > limits.max_cert_bytes) {
        error = "serialized obligation exceeds max_cert_bytes";
        return ProofStatus::ResourceLimit;
    }

    LineReader reader(input);
    if (!expect_exact_line(reader, kObligationHeader, error)) {
        return ProofStatus::InvalidCertificate;
    }

    ProofObligation parsed;
    std::string_view val;

    if (!expect_key_value(reader, "obligation_id=", val, error) ||
        !percent_decode(val, parsed.obligation_id, error)) {
        return ProofStatus::InvalidCertificate;
    }

    if (!expect_key_value(reader, "proposition=", val, error)) {
        return ProofStatus::InvalidCertificate;
    }
    const ProofStatus prop_status =
        deserialize_proposition_status(val, parsed.proposition, limits.max_prop_depth, error);
    if (prop_status != ProofStatus::Proven) {
        return prop_status;
    }

    if (!expect_key_value(reader, "source_file=", val, error) ||
        !percent_decode(val, parsed.source_file, error)) {
        return ProofStatus::InvalidCertificate;
    }

    if (!expect_key_value(reader, "source_line=", val, error) ||
        !parse_int_strict(val, parsed.source_line, error)) {
        return ProofStatus::InvalidCertificate;
    }

    if (!expect_key_value(reader, "source_column=", val, error) ||
        !parse_int_strict(val, parsed.source_column, error)) {
        return ProofStatus::InvalidCertificate;
    }

    if (!expect_key_value(reader, "origin_kind=", val, error) ||
        !percent_decode(val, parsed.origin_kind, error)) {
        return ProofStatus::InvalidCertificate;
    }

    const ProofStatus dep_status = read_string_list(
        reader,
        "dependency_count=",
        "dependency=",
        limits.max_dependencies,
        true,
        parsed.dependency_ids,
        error);
    if (dep_status != ProofStatus::Proven) {
        return dep_status;
    }

    if (!expect_key_value(reader, "spec_sha256=", val, error)) {
        return ProofStatus::InvalidCertificate;
    }
    if (!val.empty() && !is_valid_sha256_hex(val)) {
        error = "invalid spec_sha256 hex digest";
        return ProofStatus::InvalidCertificate;
    }
    parsed.spec_sha256.assign(val);

    if (!expect_exact_line(reader, kObligationFooter, error)) {
        return ProofStatus::InvalidCertificate;
    }
    if (!reader.at_end()) {
        error = "trailing garbage after obligation";
        return ProofStatus::InvalidCertificate;
    }

    out = std::move(parsed);
    return ProofStatus::Proven;
}

std::string serialize_certificate_body(const ProofCertificate& cert) {
    std::string body;
    body.append(kProofFormatVersion);
    body.push_back('\n');

    append_kv_encoded(body, "obligation_id", cert.obligation_id);
    append_kv_encoded(body, "generator_kind", cert.generator_kind);

    body.append("conclusion_step_id=");
    body.append(std::to_string(cert.conclusion_step_id));
    body.push_back('\n');

    append_string_list(body, "declared_assumption_count", "declared_assumption",
                       cert.declared_assumptions);
    append_string_list(body, "declared_axiom_count", "declared_axiom",
                       cert.declared_axioms);
    append_string_list(body, "dependency_count", "dependency",
                       cert.dependencies);

    body.append("step_count=");
    body.append(std::to_string(cert.steps.size()));
    body.push_back('\n');

    for (const ProofStep& step : cert.steps) {
        body.append("step=");
        body.append(std::to_string(step.step_id));
        body.push_back(' ');
        body.append(proof_rule_name(step.rule));
        body.push_back(' ');
        body.append(std::to_string(step.discharged_step_id));
        body.push_back(' ');
        append_percent_encoded(body, step.label);
        body.push_back(' ');
        body.append(step.ref_prop_sha256.empty() ? std::string_view("-")
                                                 : std::string_view(step.ref_prop_sha256));
        body.push_back(' ');
        body.append(std::to_string(step.premises.size()));
        for (std::uint64_t premise_id : step.premises) {
            body.push_back(' ');
            body.append(std::to_string(premise_id));
        }
        body.push_back(' ');
        append_proposition_iterative(body, step.conclusion);
        body.push_back('\n');
    }

    body.append(kCertEndSteps);
    body.push_back('\n');
    return body;
}

} // namespace

std::string serialize_proposition(const Proposition& prop) {
    std::string out;
    append_proposition_iterative(out, prop);
    return out;
}

bool deserialize_proposition(std::string_view input,
                             Proposition& out,
                             std::size_t max_depth,
                             std::string& error) {
    error.clear();
    return deserialize_proposition_status(input, out, max_depth, error) == ProofStatus::Proven;
}

std::string serialize_obligation(const ProofObligation& obligation) {
    std::string out;
    out.append(kObligationHeader);
    out.push_back('\n');

    append_kv_encoded(out, "obligation_id", obligation.obligation_id);

    out.append("proposition=");
    append_proposition_iterative(out, obligation.proposition);
    out.push_back('\n');

    append_kv_encoded(out, "source_file", obligation.source_file);

    out.append("source_line=");
    out.append(std::to_string(obligation.source_line));
    out.push_back('\n');

    out.append("source_column=");
    out.append(std::to_string(obligation.source_column));
    out.push_back('\n');

    append_kv_encoded(out, "origin_kind", obligation.origin_kind);

    append_string_list(out, "dependency_count", "dependency", obligation.dependency_ids);

    out.append("spec_sha256=");
    out.append(obligation.spec_sha256);
    out.push_back('\n');

    out.append(kObligationFooter);
    out.push_back('\n');
    return out;
}

bool deserialize_obligation(std::string_view input,
                            ProofObligation& out,
                            const CheckerLimits& limits,
                            std::string& error) {
    error.clear();
    return deserialize_obligation_status(input, out, limits, error) == ProofStatus::Proven;
}

std::string serialize_certificate(const ProofCertificate& cert) {
    std::string body = serialize_certificate_body(cert);
    const std::string digest = sha256_hex(body);
    body.append(kIntegrityPrefix);
    body.append(digest);
    body.push_back('\n');
    return body;
}

ProofStatus deserialize_certificate(std::string_view input,
                                    ProofCertificate& out,
                                    const CheckerLimits& limits,
                                    std::string& error) {
    error.clear();

    if (input.size() > limits.max_cert_bytes) {
        error = "serialized certificate exceeds max_cert_bytes";
        return ProofStatus::ResourceLimit;
    }

    if (input.empty() || input.back() != '\n') {
        error = "missing trailing newline in certificate";
        return ProofStatus::InvalidCertificate;
    }

    // Locate the mandatory integrity_sha256 footer line.
    const std::string_view without_last_nl = input.substr(0, input.size() - 1);
    const std::size_t last_nl = without_last_nl.rfind('\n');
    if (last_nl == std::string_view::npos) {
        error = "missing integrity_sha256 footer";
        return ProofStatus::InvalidCertificate;
    }

    const std::string_view body = input.substr(0, last_nl + 1);
    const std::string_view footer_line = without_last_nl.substr(last_nl + 1);

    if (footer_line.size() < kIntegrityPrefix.size() ||
        footer_line.substr(0, kIntegrityPrefix.size()) != kIntegrityPrefix) {
        error = "missing or malformed integrity_sha256 footer";
        return ProofStatus::InvalidCertificate;
    }

    const std::string_view claimed_digest = footer_line.substr(kIntegrityPrefix.size());
    if (!is_valid_sha256_hex(claimed_digest)) {
        error = "invalid integrity_sha256 hex digest";
        return ProofStatus::InvalidCertificate;
    }

    const std::string computed_digest = sha256_hex(body);
    if (!constant_time_equal(computed_digest, claimed_digest)) {
        error = "integrity_sha256 mismatch";
        return ProofStatus::InvalidCertificate;
    }

    LineReader reader(body);
    if (!expect_exact_line(reader, kProofFormatVersion, error)) {
        return ProofStatus::InvalidCertificate;
    }

    ProofCertificate parsed;
    parsed.format_version.assign(kProofFormatVersion);
    std::string_view val;

    if (!expect_key_value(reader, "obligation_id=", val, error) ||
        !percent_decode(val, parsed.obligation_id, error)) {
        return ProofStatus::InvalidCertificate;
    }

    if (!expect_key_value(reader, "generator_kind=", val, error) ||
        !percent_decode(val, parsed.generator_kind, error)) {
        return ProofStatus::InvalidCertificate;
    }

    if (!expect_key_value(reader, "conclusion_step_id=", val, error) ||
        !parse_int_strict(val, parsed.conclusion_step_id, error)) {
        return ProofStatus::InvalidCertificate;
    }

    const ProofStatus assum_status = read_string_list(
        reader,
        "declared_assumption_count=",
        "declared_assumption=",
        limits.max_steps,
        true,
        parsed.declared_assumptions,
        error);
    if (assum_status != ProofStatus::Proven) {
        return assum_status;
    }

    const ProofStatus axiom_status = read_string_list(
        reader,
        "declared_axiom_count=",
        "declared_axiom=",
        limits.max_steps,
        true,
        parsed.declared_axioms,
        error);
    if (axiom_status != ProofStatus::Proven) {
        return axiom_status;
    }

    const ProofStatus dep_status = read_string_list(
        reader,
        "dependency_count=",
        "dependency=",
        limits.max_dependencies,
        true,
        parsed.dependencies,
        error);
    if (dep_status != ProofStatus::Proven) {
        return dep_status;
    }

    if (!expect_key_value(reader, "step_count=", val, error)) {
        return ProofStatus::InvalidCertificate;
    }
    std::size_t step_count = 0;
    if (!parse_int_strict(val, step_count, error)) {
        return ProofStatus::InvalidCertificate;
    }
    if (step_count > limits.max_steps) {
        error = "step_count exceeds max_steps";
        return ProofStatus::ResourceLimit;
    }
    if (step_count > reader.remaining()) {
        error = "step_count exceeds remaining input";
        return ProofStatus::InvalidCertificate;
    }

    parsed.steps.reserve(step_count);
    std::unordered_set<std::uint64_t> seen_step_ids;
    seen_step_ids.reserve(step_count);

    for (std::size_t i = 0; i < step_count; ++i) {
        std::string_view step_val;
        if (!expect_key_value(reader, "step=", step_val, error)) {
            return ProofStatus::InvalidCertificate;
        }

        std::size_t pos = 0;
        std::string_view tok;
        ProofStep step;

        if (!next_space_token(step_val, pos, tok) ||
            !parse_int_strict(tok, step.step_id, error)) {
            return ProofStatus::InvalidCertificate;
        }
        if (!seen_step_ids.insert(step.step_id).second) {
            error = "duplicate step_id in certificate";
            return ProofStatus::InvalidCertificate;
        }

        if (!next_space_token(step_val, pos, tok) ||
            !parse_proof_rule(tok, step.rule)) {
            error = "unknown proof rule in certificate step";
            return ProofStatus::InvalidCertificate;
        }

        if (!next_space_token(step_val, pos, tok) ||
            !parse_int_strict(tok, step.discharged_step_id, error)) {
            return ProofStatus::InvalidCertificate;
        }

        if (!next_space_token(step_val, pos, tok) ||
            !percent_decode(tok, step.label, error)) {
            return ProofStatus::InvalidCertificate;
        }

        if (!next_space_token(step_val, pos, tok)) {
            error = "missing ref_prop_sha256 in certificate step";
            return ProofStatus::InvalidCertificate;
        }
        if (tok != "-") {
            if (!is_valid_sha256_hex(tok)) {
                error = "invalid ref_prop_sha256 hex digest in certificate step";
                return ProofStatus::InvalidCertificate;
            }
            step.ref_prop_sha256.assign(tok);
        }

        std::size_t premise_count = 0;
        if (!next_space_token(step_val, pos, tok) ||
            !parse_int_strict(tok, premise_count, error)) {
            return ProofStatus::InvalidCertificate;
        }
        if (premise_count > limits.max_steps) {
            error = "premise count exceeds max_steps";
            return ProofStatus::ResourceLimit;
        }
        if (premise_count > step_val.size()) {
            error = "premise count exceeds remaining step record";
            return ProofStatus::InvalidCertificate;
        }

        step.premises.reserve(premise_count);
        for (std::size_t p = 0; p < premise_count; ++p) {
            std::uint64_t premise_id = 0;
            if (!next_space_token(step_val, pos, tok) ||
                !parse_int_strict(tok, premise_id, error)) {
                return ProofStatus::InvalidCertificate;
            }
            step.premises.push_back(premise_id);
        }

        const std::string_view prop_sv = step_val.substr(pos);
        const ProofStatus prop_status =
            deserialize_proposition_status(prop_sv, step.conclusion, limits.max_prop_depth, error);
        if (prop_status != ProofStatus::Proven) {
            return prop_status;
        }

        parsed.steps.push_back(std::move(step));
    }

    if (!expect_exact_line(reader, kCertEndSteps, error)) {
        return ProofStatus::InvalidCertificate;
    }
    if (!reader.at_end()) {
        error = "trailing garbage before integrity_sha256 footer";
        return ProofStatus::InvalidCertificate;
    }

    parsed.integrity_sha256.assign(claimed_digest);
    out = std::move(parsed);
    return ProofStatus::Proven;
}

std::string serialize_bundle(const ProofObligation& obligation,
                             const ProofCertificate& cert) {
    std::string out;
    out.append(kBundleHeader);
    out.append(serialize_obligation(obligation));
    out.append(kBundleCertSep);
    out.append(serialize_certificate(cert));
    out.append(kBundleFooter);
    return out;
}

ProofStatus deserialize_bundle(std::string_view input,
                               ProofObligation& ob,
                               ProofCertificate& cert,
                               const CheckerLimits& limits,
                               std::string& error) {
    error.clear();

    if (input.size() > limits.max_cert_bytes) {
        error = "serialized bundle exceeds max_cert_bytes";
        return ProofStatus::ResourceLimit;
    }

    if (input.size() < kBundleHeader.size() ||
        input.substr(0, kBundleHeader.size()) != kBundleHeader) {
        error = "invalid or missing bundle header";
        return ProofStatus::InvalidCertificate;
    }

    if (input.size() < kBundleHeader.size() + kBundleFooter.size() ||
        input.substr(input.size() - kBundleFooter.size()) != kBundleFooter) {
        error = "invalid or missing bundle footer";
        return ProofStatus::InvalidCertificate;
    }

    const std::string_view inner = input.substr(
        kBundleHeader.size(),
        input.size() - kBundleHeader.size() - kBundleFooter.size());

    const std::string_view sep_marker = "\nEND-OBLIGATION\n---CERTIFICATE---\n";
    const std::size_t sep_pos = inner.find(sep_marker);
    if (sep_pos == std::string_view::npos) {
        error = "missing certificate separator in bundle";
        return ProofStatus::InvalidCertificate;
    }

    const std::size_t ob_end = sep_pos + std::string_view("\nEND-OBLIGATION\n").size();
    const std::string_view ob_sv = inner.substr(0, ob_end);
    const std::string_view cert_sv = inner.substr(sep_pos + sep_marker.size());

    ProofObligation parsed_ob;
    const ProofStatus ob_status =
        deserialize_obligation_status(ob_sv, parsed_ob, limits, error);
    if (ob_status != ProofStatus::Proven) {
        return ob_status;
    }

    ProofCertificate parsed_cert;
    const ProofStatus cert_status =
        deserialize_certificate(cert_sv, parsed_cert, limits, error);
    if (cert_status != ProofStatus::Proven) {
        return cert_status;
    }

    ob = std::move(parsed_ob);
    cert = std::move(parsed_cert);
    return ProofStatus::Proven;
}

} // namespace nirq::nve::proof
