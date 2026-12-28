#include "nirqoba/NVE/ProofIR.h"

#include "nirqoba/NVE/ProofCrypto.h"

#include <algorithm>
#include <sstream>
#include <utility>

namespace nirq::nve::proof {
namespace {

void append_length_prefixed(std::string& out, std::string_view value) {
    out.append(std::to_string(value.size()));
    out.push_back(':');
    out.append(value);
}

void append_json_escaped(std::string& out, std::string_view value) {
    static constexpr char kHexDigits[] = "0123456789abcdef";
    out.push_back('"');
    for (unsigned char ch : value) {
        switch (ch) {
        case '"':
            out.append("\\\"");
            break;
        case '\\':
            out.append("\\\\");
            break;
        case '\b':
            out.append("\\b");
            break;
        case '\f':
            out.append("\\f");
            break;
        case '\n':
            out.append("\\n");
            break;
        case '\r':
            out.append("\\r");
            break;
        case '\t':
            out.append("\\t");
            break;
        default:
            if (ch < 0x20u) {
                out.append("\\u00");
                out.push_back(kHexDigits[(ch >> 4u) & 0x0fu]);
                out.push_back(kHexDigits[ch & 0x0fu]);
            } else {
                out.push_back(static_cast<char>(ch));
            }
            break;
        }
    }
    out.push_back('"');
}

void append_json_string_array(std::string& out, const std::vector<std::string>& items) {
    out.push_back('[');
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i > 0) {
            out.append(", ");
        }
        append_json_escaped(out, items[i]);
    }
    out.push_back(']');
}

void append_text_list(std::string& out, std::string_view label, const std::vector<std::string>& items) {
    out.append(label);
    out.append(": ");
    if (items.empty()) {
        out.append("(none)\n");
        return;
    }
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i > 0) {
            out.append(", ");
        }
        out.append(items[i]);
    }
    out.push_back('\n');
}

} // namespace

std::string_view proof_status_name(ProofStatus status) {
    switch (status) {
    case ProofStatus::Proven:
        return "Proven";
    case ProofStatus::Disproven:
        return "Disproven";
    case ProofStatus::Unproven:
        return "Unproven";
    case ProofStatus::Unsupported:
        return "Unsupported";
    case ProofStatus::InvalidCertificate:
        return "InvalidCertificate";
    case ProofStatus::ResourceLimit:
        return "ResourceLimit";
    }
    return "Unproven";
}

bool parse_proof_status(std::string_view text, ProofStatus& out) {
    if (text == "Proven") {
        out = ProofStatus::Proven;
        return true;
    }
    if (text == "Disproven") {
        out = ProofStatus::Disproven;
        return true;
    }
    if (text == "Unproven") {
        out = ProofStatus::Unproven;
        return true;
    }
    if (text == "Unsupported") {
        out = ProofStatus::Unsupported;
        return true;
    }
    if (text == "InvalidCertificate") {
        out = ProofStatus::InvalidCertificate;
        return true;
    }
    if (text == "ResourceLimit") {
        out = ProofStatus::ResourceLimit;
        return true;
    }
    return false;
}

int proof_status_exit_code(ProofStatus status) {
    switch (status) {
    case ProofStatus::Proven:
        return 0;
    case ProofStatus::Disproven:
        return 2;
    case ProofStatus::Unproven:
        return 3;
    case ProofStatus::Unsupported:
        return 4;
    case ProofStatus::InvalidCertificate:
        return 5;
    case ProofStatus::ResourceLimit:
        return 6;
    }
    return 3;
}

std::string_view prop_kind_name(PropKind kind) {
    switch (kind) {
    case PropKind::BoolConst:
        return "BoolConst";
    case PropKind::IntConst:
        return "IntConst";
    case PropKind::Var:
        return "Var";
    case PropKind::Not:
        return "Not";
    case PropKind::And:
        return "And";
    case PropKind::Or:
        return "Or";
    case PropKind::Implies:
        return "Implies";
    case PropKind::Iff:
        return "Iff";
    case PropKind::Eq:
        return "Eq";
    case PropKind::Ne:
        return "Ne";
    case PropKind::Lt:
        return "Lt";
    case PropKind::Le:
        return "Le";
    case PropKind::Gt:
        return "Gt";
    case PropKind::Ge:
        return "Ge";
    case PropKind::InRange:
        return "InRange";
    case PropKind::ForAll:
        return "ForAll";
    case PropKind::Exists:
        return "Exists";
    }
    return "BoolConst";
}

bool parse_prop_kind(std::string_view text, PropKind& out) {
    if (text == "BoolConst") {
        out = PropKind::BoolConst;
        return true;
    }
    if (text == "IntConst") {
        out = PropKind::IntConst;
        return true;
    }
    if (text == "Var") {
        out = PropKind::Var;
        return true;
    }
    if (text == "Not") {
        out = PropKind::Not;
        return true;
    }
    if (text == "And") {
        out = PropKind::And;
        return true;
    }
    if (text == "Or") {
        out = PropKind::Or;
        return true;
    }
    if (text == "Implies") {
        out = PropKind::Implies;
        return true;
    }
    if (text == "Iff") {
        out = PropKind::Iff;
        return true;
    }
    if (text == "Eq") {
        out = PropKind::Eq;
        return true;
    }
    if (text == "Ne") {
        out = PropKind::Ne;
        return true;
    }
    if (text == "Lt") {
        out = PropKind::Lt;
        return true;
    }
    if (text == "Le") {
        out = PropKind::Le;
        return true;
    }
    if (text == "Gt") {
        out = PropKind::Gt;
        return true;
    }
    if (text == "Ge") {
        out = PropKind::Ge;
        return true;
    }
    if (text == "InRange") {
        out = PropKind::InRange;
        return true;
    }
    if (text == "ForAll") {
        out = PropKind::ForAll;
        return true;
    }
    if (text == "Exists") {
        out = PropKind::Exists;
        return true;
    }
    return false;
}

Proposition Proposition::make_bool(bool value) {
    Proposition p;
    p.kind = PropKind::BoolConst;
    p.bool_val = value;
    return p;
}

Proposition Proposition::make_int(std::int64_t value) {
    Proposition p;
    p.kind = PropKind::IntConst;
    p.int_val = value;
    return p;
}

Proposition Proposition::make_var(std::string var_name) {
    Proposition p;
    p.kind = PropKind::Var;
    p.name = std::move(var_name);
    return p;
}

Proposition Proposition::make_not(Proposition operand) {
    Proposition p;
    p.kind = PropKind::Not;
    p.children.push_back(std::move(operand));
    return p;
}

Proposition Proposition::make_binary(PropKind kind, Proposition lhs, Proposition rhs) {
    Proposition p;
    p.kind = kind;
    p.children.reserve(2);
    p.children.push_back(std::move(lhs));
    p.children.push_back(std::move(rhs));
    return p;
}

Proposition Proposition::make_in_range(std::string var_name, std::int64_t lo, std::int64_t hi) {
    Proposition p;
    p.kind = PropKind::InRange;
    p.name = std::move(var_name);
    p.range_lo = lo;
    p.range_hi = hi;
    return p;
}

bool Proposition::equals(const Proposition& other) const {
    std::vector<std::pair<const Proposition*, const Proposition*>> worklist;
    worklist.emplace_back(this, &other);

    while (!worklist.empty()) {
        const auto [a, b] = worklist.back();
        worklist.pop_back();

        if (a->kind != b->kind ||
            a->bool_val != b->bool_val ||
            a->int_val != b->int_val ||
            a->range_lo != b->range_lo ||
            a->range_hi != b->range_hi ||
            a->name != b->name ||
            a->children.size() != b->children.size()) {
            return false;
        }

        for (std::size_t i = 0; i < a->children.size(); ++i) {
            worklist.emplace_back(&a->children[i], &b->children[i]);
        }
    }
    return true;
}

std::size_t Proposition::depth() const {
    std::vector<std::pair<const Proposition*, std::size_t>> worklist;
    worklist.emplace_back(this, 1);
    std::size_t max_depth = 1;

    while (!worklist.empty()) {
        const auto [node, current_depth] = worklist.back();
        worklist.pop_back();

        if (current_depth > max_depth) {
            max_depth = current_depth;
        }
        if (max_depth > kHardMaxDepth) {
            return kHardMaxDepth + 1;
        }

        for (const Proposition& child : node->children) {
            worklist.emplace_back(&child, current_depth + 1);
        }
    }
    return max_depth;
}

std::string Proposition::canonical_string() const {
    struct Frame {
        const Proposition* node;
        bool closing;
    };

    std::string out;
    std::vector<Frame> worklist;
    worklist.push_back(Frame{this, false});

    while (!worklist.empty()) {
        const Frame frame = worklist.back();
        worklist.pop_back();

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
            append_length_prefixed(out, node.name);
            out.push_back(')');
            break;
        case PropKind::InRange:
            out.push_back(' ');
            append_length_prefixed(out, node.name);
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
            out.push_back(' ');
            out.append(std::to_string(node.children.size()));
            worklist.push_back(Frame{nullptr, true});
            for (std::size_t i = node.children.size(); i-- > 0;) {
                worklist.push_back(Frame{&node.children[i], false});
            }
            break;
        case PropKind::ForAll:
        case PropKind::Exists:
            out.push_back(' ');
            append_length_prefixed(out, node.name);
            out.push_back(' ');
            out.append(std::to_string(node.children.size()));
            worklist.push_back(Frame{nullptr, true});
            for (std::size_t i = node.children.size(); i-- > 0;) {
                worklist.push_back(Frame{&node.children[i], false});
            }
            break;
        }
    }

    return out;
}

std::string Proposition::sha256() const {
    return sha256_hex(canonical_string());
}

std::string_view proof_rule_name(ProofRule rule) {
    switch (rule) {
    case ProofRule::Assumption:
        return "Assumption";
    case ProofRule::Axiom:
        return "Axiom";
    case ProofRule::TrueIntro:
        return "TrueIntro";
    case ProofRule::Refl:
        return "Refl";
    case ProofRule::AndIntro:
        return "AndIntro";
    case ProofRule::AndElimLeft:
        return "AndElimLeft";
    case ProofRule::AndElimRight:
        return "AndElimRight";
    case ProofRule::OrIntroLeft:
        return "OrIntroLeft";
    case ProofRule::OrIntroRight:
        return "OrIntroRight";
    case ProofRule::ImpliesElim:
        return "ImpliesElim";
    case ProofRule::ImpliesIntro:
        return "ImpliesIntro";
    case ProofRule::OrElim:
        return "OrElim";
    case ProofRule::NotIntro:
        return "NotIntro";
    case ProofRule::NotElim:
        return "NotElim";
    case ProofRule::DoubleNegElim:
        return "DoubleNegElim";
    case ProofRule::ExFalso:
        return "ExFalso";
    case ProofRule::IntCompareEval:
        return "IntCompareEval";
    case ProofRule::IntervalEntails:
        return "IntervalEntails";
    case ProofRule::IntervalCompare:
        return "IntervalCompare";
    case ProofRule::DependencyRef:
        return "DependencyRef";
    }
    return "Assumption";
}

bool parse_proof_rule(std::string_view text, ProofRule& out) {
    if (text == "Assumption") {
        out = ProofRule::Assumption;
        return true;
    }
    if (text == "Axiom") {
        out = ProofRule::Axiom;
        return true;
    }
    if (text == "TrueIntro") {
        out = ProofRule::TrueIntro;
        return true;
    }
    if (text == "Refl") {
        out = ProofRule::Refl;
        return true;
    }
    if (text == "AndIntro") {
        out = ProofRule::AndIntro;
        return true;
    }
    if (text == "AndElimLeft") {
        out = ProofRule::AndElimLeft;
        return true;
    }
    if (text == "AndElimRight") {
        out = ProofRule::AndElimRight;
        return true;
    }
    if (text == "OrIntroLeft") {
        out = ProofRule::OrIntroLeft;
        return true;
    }
    if (text == "OrIntroRight") {
        out = ProofRule::OrIntroRight;
        return true;
    }
    if (text == "ImpliesElim") {
        out = ProofRule::ImpliesElim;
        return true;
    }
    if (text == "ImpliesIntro") {
        out = ProofRule::ImpliesIntro;
        return true;
    }
    if (text == "OrElim") {
        out = ProofRule::OrElim;
        return true;
    }
    if (text == "NotIntro") {
        out = ProofRule::NotIntro;
        return true;
    }
    if (text == "NotElim") {
        out = ProofRule::NotElim;
        return true;
    }
    if (text == "DoubleNegElim") {
        out = ProofRule::DoubleNegElim;
        return true;
    }
    if (text == "ExFalso") {
        out = ProofRule::ExFalso;
        return true;
    }
    if (text == "IntCompareEval") {
        out = ProofRule::IntCompareEval;
        return true;
    }
    if (text == "IntervalEntails") {
        out = ProofRule::IntervalEntails;
        return true;
    }
    if (text == "IntervalCompare") {
        out = ProofRule::IntervalCompare;
        return true;
    }
    if (text == "DependencyRef") {
        out = ProofRule::DependencyRef;
        return true;
    }
    return false;
}

std::string TrustReport::format_text() const {
    std::string out;
    out.append("status: ");
    out.append(proof_status_name(status));
    out.push_back('\n');

    out.append("checker_id: ");
    out.append(checker_id);
    out.push_back('\n');

    out.append("obligation_id: ");
    out.append(obligation_id);
    out.push_back('\n');

    out.append("proposition: ");
    out.append(proposition);
    out.push_back('\n');

    out.append("origin_kind: ");
    out.append(origin_kind);
    out.push_back('\n');

    out.append("spec_sha256: ");
    out.append(spec_sha256);
    out.push_back('\n');

    out.append("generator_kind: ");
    out.append(generator_kind);
    out.push_back('\n');

    out.append("generator_trusted: ");
    out.append(generator_trusted ? "true" : "false");
    out.push_back('\n');

    append_text_list(out, "trusted_assumptions", trusted_assumptions);
    append_text_list(out, "trusted_axioms", trusted_axioms);
    append_text_list(out, "dependencies_used", dependencies_used);
    append_text_list(out, "unresolved_obligations", unresolved_obligations);
    append_text_list(out, "tcb_components", tcb_components);

    if (!detail.empty()) {
        out.append("detail: ");
        out.append(detail);
        out.push_back('\n');
    }
    if (!spec_validity_note.empty()) {
        out.append("spec_validity_note: ");
        out.append(spec_validity_note);
        out.push_back('\n');
    }
    return out;
}

std::string TrustReport::format_json() const {
    std::string out;
    out.append("{\n");

    out.append("  \"status\": ");
    append_json_escaped(out, proof_status_name(status));
    out.append(",\n");

    out.append("  \"checker_id\": ");
    append_json_escaped(out, checker_id);
    out.append(",\n");

    out.append("  \"obligation_id\": ");
    append_json_escaped(out, obligation_id);
    out.append(",\n");

    out.append("  \"proposition\": ");
    append_json_escaped(out, proposition);
    out.append(",\n");

    out.append("  \"origin_kind\": ");
    append_json_escaped(out, origin_kind);
    out.append(",\n");

    out.append("  \"spec_sha256\": ");
    append_json_escaped(out, spec_sha256);
    out.append(",\n");

    out.append("  \"generator_kind\": ");
    append_json_escaped(out, generator_kind);
    out.append(",\n");

    out.append("  \"generator_trusted\": ");
    out.append(generator_trusted ? "true" : "false");
    out.append(",\n");

    out.append("  \"trusted_assumptions\": ");
    append_json_string_array(out, trusted_assumptions);
    out.append(",\n");

    out.append("  \"trusted_axioms\": ");
    append_json_string_array(out, trusted_axioms);
    out.append(",\n");

    out.append("  \"dependencies_used\": ");
    append_json_string_array(out, dependencies_used);
    out.append(",\n");

    out.append("  \"unresolved_obligations\": ");
    append_json_string_array(out, unresolved_obligations);
    out.append(",\n");

    out.append("  \"tcb_components\": ");
    append_json_string_array(out, tcb_components);
    out.append(",\n");

    out.append("  \"detail\": ");
    append_json_escaped(out, detail);
    out.append(",\n");

    out.append("  \"spec_validity_note\": ");
    append_json_escaped(out, spec_validity_note);
    out.append("\n}\n");

    return out;
}

} // namespace nirq::nve::proof
