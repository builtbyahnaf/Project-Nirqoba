#include "nirqoba/NVE/TVArtifacts.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <sstream>

namespace nirq::nve::tv {
namespace {

std::string_view trim_view(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r'))
    s.remove_prefix(1);
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r'))
    s.remove_suffix(1);
  return s;
}

std::string trim_copy(std::string_view s) {
  return std::string(trim_view(s));
}

bool starts_with(std::string_view s, std::string_view prefix) {
  return s.size() >= prefix.size() && s.substr(0, prefix.size()) == prefix;
}

std::vector<std::string_view> split_lines(std::string_view text) {
  std::vector<std::string_view> lines;
  std::size_t start = 0;
  while (start <= text.size()) {
    const std::size_t pos = text.find('\n', start);
    if (pos == std::string_view::npos) {
      lines.push_back(text.substr(start));
      break;
    }
    lines.push_back(text.substr(start, pos - start));
    start = pos + 1;
    if (start == text.size()) break;
  }
  return lines;
}

std::vector<std::string> split_top_level(std::string_view text, char delim) {
  std::vector<std::string> parts;
  int paren = 0, brace = 0, bracket = 0, angle = 0;
  bool in_string = false;
  std::size_t start = 0;
  for (std::size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    if (in_string) {
      if (c == '\\' && i + 1 < text.size()) ++i;
      else if (c == '"') in_string = false;
      continue;
    }
    if (c == '"') { in_string = true; continue; }
    if (c == '(') ++paren;
    else if (c == ')') --paren;
    else if (c == '{') ++brace;
    else if (c == '}') --brace;
    else if (c == '[') ++bracket;
    else if (c == ']') --bracket;
    else if (c == '<') ++angle;
    else if (c == '>') --angle;
    if (c == delim && paren == 0 && brace == 0 && bracket == 0 && angle == 0) {
      parts.emplace_back(text.substr(start, i - start));
      start = i + 1;
    }
  }
  parts.emplace_back(text.substr(start));
  return parts;
}

std::string normalize_expr_impl(std::string_view input) {
  std::string stripped = trim_copy(input);
  // Remove balanced outer parentheses repeatedly.
  for (;;) {
    if (stripped.size() < 2 || stripped.front() != '(' || stripped.back() != ')')
      break;
    int depth = 0;
    bool wraps = true;
    bool in_string = false;
    for (std::size_t i = 0; i < stripped.size(); ++i) {
      const char c = stripped[i];
      if (in_string) {
        if (c == '\\' && i + 1 < stripped.size()) ++i;
        else if (c == '"') in_string = false;
        continue;
      }
      if (c == '"') { in_string = true; continue; }
      if (c == '(') ++depth;
      else if (c == ')') {
        --depth;
        if (depth == 0 && i + 1 < stripped.size()) { wraps = false; break; }
      }
    }
    if (!wraps || depth != 0) break;
    stripped = trim_copy(std::string_view(stripped).substr(1, stripped.size() - 2));
  }
  // Collapse whitespace outside quoted literals.
  std::string out;
  out.reserve(stripped.size());
  bool in_string = false;
  bool pending_space = false;
  for (std::size_t i = 0; i < stripped.size(); ++i) {
    const char c = stripped[i];
    if (in_string) {
      out.push_back(c);
      if (c == '\\' && i + 1 < stripped.size()) {
        out.push_back(stripped[++i]);
      } else if (c == '"') {
        in_string = false;
      }
      continue;
    }
    if (c == '"') {
      if (pending_space && !out.empty()) out.push_back(' ');
      pending_space = false;
      in_string = true;
      out.push_back(c);
      continue;
    }
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
      pending_space = true;
      continue;
    }
    if (pending_space && !out.empty()) out.push_back(' ');
    pending_space = false;
    out.push_back(c);
  }
  return out;
}

std::string unescape_quoted(std::string_view raw) {
  std::string out;
  out.reserve(raw.size());
  for (std::size_t i = 0; i < raw.size(); ++i) {
    const char c = raw[i];
    if (c != '\\' || i + 1 >= raw.size()) {
      out.push_back(c);
      continue;
    }
    const char next = raw[++i];
    switch (next) {
    case 'n': out.push_back('\n'); break;
    case 'r': out.push_back('\r'); break;
    case 't': out.push_back('\t'); break;
    case '"': out.push_back('"'); break;
    case '\\': out.push_back('\\'); break;
    default: out.push_back('\\'); out.push_back(next); break;
    }
  }
  return out;
}

bool extract_quoted(std::string_view text, std::size_t open_quote,
                    std::string& raw_out, std::size_t* close_out = nullptr) {
  if (open_quote >= text.size() || text[open_quote] != '"') return false;
  std::string raw;
  for (std::size_t i = open_quote + 1; i < text.size(); ++i) {
    const char c = text[i];
    if (c == '\\' && i + 1 < text.size()) {
      raw.push_back(c);
      raw.push_back(text[++i]);
      continue;
    }
    if (c == '"') {
      raw_out = std::move(raw);
      if (close_out) *close_out = i;
      return true;
    }
    raw.push_back(c);
  }
  return false;
}

int hex_digit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

std::string decode_manifest_text(std::string_view encoded) {
  std::string out;
  out.reserve(encoded.size());
  for (std::size_t i = 0; i < encoded.size(); ++i) {
    if (encoded[i] == '%' && i + 2 < encoded.size()) {
      const int hi = hex_digit(encoded[i + 1]);
      const int lo = hex_digit(encoded[i + 2]);
      if (hi >= 0 && lo >= 0) {
        out.push_back(static_cast<char>((hi << 4) | lo));
        i += 2;
        continue;
      }
    }
    out.push_back(encoded[i]);
  }
  return out;
}

bool parse_u64_dec(std::string_view text, std::uint64_t& out) {
  if (text.empty()) return false;
  if (text.size() > 1 && text[0] == '0') return false;
  for (char ch : text) {
    if (ch < '0' || ch > '9') return false;
  }
  unsigned long long value = 0;
  const auto res = std::from_chars(text.data(), text.data() + text.size(), value);
  if (res.ec != std::errc() || res.ptr != text.data() + text.size()) return false;
  out = static_cast<std::uint64_t>(value);
  return true;
}

bool is_lower_hex_16(std::string_view text) {
  if (text.size() != 16) return false;
  for (char ch : text) {
    if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) return false;
  }
  return true;
}

// The manifest header carries the FNV-1a64 digest of the record section
// produced by VerificationIR::encode_manifest. Parsing re-computes it so a
// manifest with altered records but a stale digest is rejected instead of
// being treated as canonical translation-validation evidence.
std::uint64_t fnv1a64_manifest(std::string_view text) {
  std::uint64_t hash = 1469598103934665603ULL;
  for (unsigned char c : text) {
    hash ^= static_cast<std::uint64_t>(c);
    hash *= 1099511628211ULL;
  }
  return hash;
}

std::string manifest_digest_hex(std::string_view records) {
  static constexpr char kHex[] = "0123456789abcdef";
  const std::uint64_t digest = fnv1a64_manifest(records);
  std::string out(16, '0');
  for (int i = 15; i >= 0; --i) {
    out[static_cast<std::size_t>(i)] = kHex[digest >> ((15 - i) * 4) & 0x0fu];
  }
  return out;
}

std::uint16_t read_u16(std::string_view bytes, std::size_t offset) {
  if (offset > bytes.size() || bytes.size() - offset < 2) return 0;
  return static_cast<std::uint16_t>(
      static_cast<unsigned char>(bytes[offset]) |
      (static_cast<unsigned char>(bytes[offset + 1]) << 8));
}

std::uint32_t read_u32(std::string_view bytes, std::size_t offset) {
  if (offset > bytes.size() || bytes.size() - offset < 4) return 0;
  return static_cast<std::uint32_t>(
      static_cast<unsigned char>(bytes[offset]) |
      (static_cast<unsigned char>(bytes[offset + 1]) << 8) |
      (static_cast<unsigned char>(bytes[offset + 2]) << 16) |
      (static_cast<unsigned char>(bytes[offset + 3]) << 24));
}

std::int16_t read_i16(std::string_view bytes, std::size_t offset) {
  return static_cast<std::int16_t>(read_u16(bytes, offset));
}

std::string normalize_ast_type_impl(std::string_view raw,
                                    const std::set<std::string>& structs) {
  std::string type = trim_copy(raw);
  if (type.empty()) return {};
  if (type.size() > 2 && type.compare(type.size() - 2, 2, "[]") == 0) {
    const std::string inner = normalize_ast_type_impl(
        std::string_view(type).substr(0, type.size() - 2), structs);
    return inner.empty() ? std::string() : "array(" + inner + ")";
  }
  const std::size_t lb = type.rfind('[');
  if (lb != std::string::npos && type.back() == ']' && lb > 0) {
    const std::string count = type.substr(lb + 1, type.size() - lb - 2);
    std::uint64_t n = 0;
    if (!parse_u64_dec(count, n)) return {};
    const std::string element = normalize_ast_type_impl(
        std::string_view(type).substr(0, lb), structs);
    if (element.empty()) return {};
    return "array(" + std::to_string(n) + "," + element + ")";
  }
  if (type.back() == '*') {
    const std::string base = trim_copy(std::string_view(type).substr(0, type.size() - 1));
    if (base == "uint8" || base == "int8" || base == "uint" || base == "int")
      return "ptr";
    return {};
  }
  if (type == "int" || type == "int64" || type == "uint64" || type == "uint")
    return "i64";
  if (type == "int32" || type == "uint32") return "i32";
  if (type == "int16" || type == "uint16") return "i16";
  if (type == "int8" || type == "uint8") return "i8";
  if (type == "bool") return "i1";
  if (type == "string" || type == "ptr") return "ptr";
  if (type == "void") return "void";
  if (structs.count(type)) return "struct(" + type + ")";
  return {};
}

std::string normalize_ir_type_impl(std::string_view raw) {
  std::string type = trim_copy(raw);
  if (type.empty()) return {};
  // Strip trailing MLIR parameter attributes (for example
  // "!llvm.ptr {llvm.nocapture}").
  if (const std::size_t attr = type.find(" {"); attr != std::string::npos) {
    type = trim_copy(std::string_view(type).substr(0, attr));
  }
  if (type == "!llvm.ptr") return "ptr";
  // MLIR LLVM array spelling: !llvm.array<3 x i64>
  if (starts_with(type, "!llvm.array<") && type.back() == '>') {
    const std::string inner = type.substr(12, type.size() - 13);
    const std::size_t x = inner.find(" x ");
    if (x == std::string::npos) return {};
    std::uint64_t n = 0;
    if (!parse_u64_dec(trim_copy(inner.substr(0, x)), n)) return {};
    const std::string elem = normalize_ir_type_impl(inner.substr(x + 3));
    if (elem.empty()) return {};
    return "array(" + std::to_string(n) + "," + elem + ")";
  }
  // TIR array spelling: A3_i64 or nested A2_A3_i64
  if (type.size() > 2 && type[0] == 'A') {
    const std::size_t underscore = type.find('_');
    if (underscore != std::string::npos) {
      std::uint64_t n = 0;
      if (!parse_u64_dec(type.substr(1, underscore - 1), n)) return {};
      const std::string elem = normalize_ir_type_impl(type.substr(underscore + 1));
      if (elem.empty()) return {};
      return "array(" + std::to_string(n) + "," + elem + ")";
    }
  }
  // LLVM array spelling: [3 x i64]
  if (type.size() > 2 && type.front() == '[' && type.back() == ']') {
    const std::string inner = type.substr(1, type.size() - 2);
    const std::size_t x = inner.find(" x ");
    if (x == std::string::npos) return {};
    std::uint64_t n = 0;
    if (!parse_u64_dec(trim_copy(inner.substr(0, x)), n)) return {};
    const std::string elem = normalize_ir_type_impl(inner.substr(x + 3));
    if (elem.empty()) return {};
    return "array(" + std::to_string(n) + "," + elem + ")";
  }
  // TIR struct spelling: S5Point (mapped from AST struct names). Optionally
  // matches MLIR !llvm.struct<...> but LLVM aggregate spelling is not tied back
  // to a struct name, so those return empty and fail closed as Unsupported.
  if (type.size() > 2 && type[0] == 'S') {
    std::size_t i = 1;
    while (i < type.size() && type[i] >= '0' && type[i] <= '9') ++i;
    if (i > 1 && i < type.size()) return "struct(" + type.substr(i) + ")";
    return {};
  }
  if (type == "i1" || type == "i8" || type == "i16" || type == "i32" ||
      type == "i64" || type == "i128")
    return type;
  if (type == "ptr" || type == "void") return type;
  return {};
}

}  // namespace

bool ObligationRecord::operator==(const ObligationRecord& other) const {
  return function == other.function && kind == other.kind &&
         state == other.state && contract == other.contract &&
         scope == other.scope && trust == other.trust && text == other.text;
}

std::string normalize_clause_text(std::string_view text) {
  return normalize_expr_impl(text);
}

std::string normalize_clause_kind(std::string_view kind) {
  const std::string k = trim_copy(kind);
  if (k == "forbid") return "reject";
  if (k == "require" || k == "assert" || k == "ensure" ||
      k == "invariant" || k == "reject")
    return k;
  return k;
}

std::string normalize_ast_type(std::string_view type,
                               const std::set<std::string>& structs) {
  return normalize_ast_type_impl(type, structs);
}

std::string normalize_ir_type(std::string_view type) {
  return normalize_ir_type_impl(type);
}

bool parse_manifest(std::string_view manifest,
                    std::vector<ObligationRecord>& out, std::string& error) {
  out.clear();
  error.clear();
  // Manifest may be embedded in a larger quoted metadata string; callers pass
  // the exact NVE-MANIFEST-V5 payload. Trim at the first quote if present.
  const std::size_t quote = manifest.find('"');
  if (quote != std::string_view::npos) manifest = manifest.substr(0, quote);
  if (!starts_with(manifest, "NVE-MANIFEST-V5|")) {
    error = "manifest missing NVE-MANIFEST-V5 header";
    return false;
  }
  const std::size_t first_sep = manifest.find(";O|");
  const std::string_view header =
      first_sep == std::string_view::npos ? manifest : manifest.substr(0, first_sep);
  const std::vector<std::string> header_parts = split_top_level(header, '|');
  if (header_parts.size() != 3) {
    error = "malformed manifest header";
    return false;
  }
  if (!is_lower_hex_16(header_parts[1])) {
    error = "malformed manifest digest";
    return false;
  }
  std::uint64_t count = 0;
  if (!parse_u64_dec(header_parts[2], count)) {
    error = "malformed manifest obligation count";
    return false;
  }
  if (first_sep == std::string_view::npos) {
    if (count != 0) {
      error = "manifest count nonzero without records";
      return false;
    }
    if (header_parts[1] != manifest_digest_hex("")) {
      error = "manifest digest does not match its records";
      return false;
    }
    return true;
  }
  std::string_view rest = manifest.substr(first_sep + 3);
  std::size_t start = 0;
  std::uint64_t seen = 0;
  while (start <= rest.size()) {
    const std::size_t sep = rest.find(";O|", start);
    const std::string_view chunk =
        sep == std::string_view::npos ? rest.substr(start) : rest.substr(start, sep - start);
    const std::vector<std::string> fields = split_top_level(chunk, '|');
    if (fields.size() < 23) {
      error = "manifest record has too few fields";
      return false;
    }
    if (fields.size() > 25) {
      error = "manifest record has too many fields";
      return false;
    }
    ObligationRecord rec;
    rec.function = decode_manifest_text(fields[1]);
    rec.kind = decode_manifest_text(fields[3]);
    rec.state = decode_manifest_text(fields[4]);
    rec.text = normalize_expr_impl(decode_manifest_text(fields[13]));
    rec.contract = decode_manifest_text(fields[20]);
    rec.scope = decode_manifest_text(fields[21]);
    rec.trust = decode_manifest_text(fields[22]);
    out.push_back(std::move(rec));
    ++seen;
    if (sep == std::string_view::npos) break;
    start = sep + 3;
  }
  if (seen != count) {
    error = "manifest count does not match record count";
    return false;
  }
  // first_sep points at the leading ';' of the record section; the digest
  // covers the encoded section beginning with 'O|'.
  if (header_parts[1] !=
      manifest_digest_hex(manifest.substr(first_sep + 1))) {
    error = "manifest digest does not match its records";
    return false;
  }
  return true;
}

namespace {

void parse_ast(std::string_view bytes, ParsedArtifact& out) {
  ArtifactSummary& s = out.summary;
  s.kind = ArtifactKind::Ast;
  const auto lines = split_lines(bytes);
  std::string current_module;
  std::string current_function;
  std::string current_mode;
  bool saw_program = false;
  for (std::string_view raw : lines) {
    const std::string line = trim_copy(raw);
    if (line.empty()) continue;
    if (starts_with(line, "// module ")) {
      const std::string_view rest = std::string_view(line).substr(10);
      const std::size_t space = rest.find(' ');
      current_module = std::string(space == std::string_view::npos ? rest : rest.substr(0, space));
      s.modules.push_back(current_module);
      current_function.clear();
      current_mode.clear();
      continue;
    }
    if (line == "program") {
      saw_program = true;
      continue;
    }
    // Struct declarations: "public struct @Name ..." / "struct @Name ..."
    const std::size_t struct_pos = line.find("struct @");
    if (struct_pos != std::string::npos) {
      const std::size_t name_start = struct_pos + 8;
      const std::size_t name_end = line.find(' ', name_start);
      s.struct_names.insert(line.substr(name_start, name_end == std::string::npos
                                                       ? std::string::npos
                                                       : name_end - name_start));
      continue;
    }
    // Function declaration/definition line.
    const std::size_t fn_pos = line.find("function @");
    if (fn_pos != std::string::npos &&
        (fn_pos == 0 || line.compare(0, fn_pos, "public ") == 0)) {
      const std::size_t name_start = fn_pos + 10;
      const std::size_t name_end = line.find(' ', name_start);
      if (name_end == std::string::npos) {
        s.well_formed = false;
        s.detail = "malformed AST function line";
        return;
      }
      const std::string name = line.substr(name_start, name_end - name_start);
      std::string ret;
      const std::size_t colon = line.find(" : ", name_end);
      if (colon != std::string::npos) {
        ret = line.substr(colon + 3);
        const std::size_t paren = ret.rfind(" (");
        if (paren != std::string::npos) ret.resize(paren);
      }
      FunctionSig sig;
      sig.name = name;
      sig.return_type = trim_copy(ret);
      sig.is_public = fn_pos > 0;
      s.function_module[name] = current_module;
      s.functions[name] = sig;
      current_function = name;
      current_mode.clear();
      continue;
    }
    if (!current_function.empty()) {
      if (starts_with(line, "param ")) {
        const std::size_t colon = line.find(" : ", 7);
        if (colon != std::string::npos)
          s.functions[current_function].param_types.push_back(trim_copy(line.substr(colon + 3)));
        continue;
      }
      if (line == "extern (no body)") {
        s.functions[current_function].is_extern = true;
        continue;
      }
      if (line == "block") continue;
      // Verify/reject block headers.
      if (line == "verify" || line == "verify runtime" || line == "verify hybrid" ||
          line == "reject" || line == "reject runtime") {
        current_mode = line;
        continue;
      }
      if (!current_mode.empty()) {
        const std::size_t space = line.find(' ');
        if (space != std::string::npos) {
          const std::string keyword = line.substr(0, space);
          if (keyword == "require" || keyword == "assert" || keyword == "ensure" ||
              keyword == "invariant" || keyword == "reject" || keyword == "forbid") {
            AstClause clause;
            clause.function = current_function;
            clause.module = current_module;
            clause.kind = normalize_clause_kind(keyword);
            clause.mode = current_mode;
            clause.text = normalize_expr_impl(line.substr(space + 1));
            s.ast_clauses.push_back(std::move(clause));
            continue;
          }
        }
      }
    }
  }
  if (!saw_program || s.modules.empty()) {
    s.well_formed = false;
    s.detail = "AST output missing program/module header";
    return;
  }
  s.entry_module = s.modules.back();
  // Re-key AST functions into qualified map: last module keeps unqualified
  // names; imported modules are qualified as <module>.<name>.
  std::map<std::string, FunctionSig> qualified;
  std::map<std::string, std::string> qualified_module;
  for (const auto& entry : s.functions) {
    const FunctionSig& sig = entry.second;
    const std::string& module = s.function_module[entry.first];
    const bool is_entry = module == s.entry_module;
    const std::string qname = is_entry ? entry.first : module + "." + entry.first;
    FunctionSig copy = sig;
    copy.name = qname;
    if (sig.is_extern) s.declarations[qname] = copy;
    else qualified[qname] = copy;
    qualified_module[qname] = module;
  }
  // Also retain raw-name lookup for AST clause attribution.
  s.functions = std::move(qualified);
  s.function_module = std::move(qualified_module);
  // Re-key clauses to qualified names.
  for (AstClause& clause : s.ast_clauses) {
    const bool is_entry = clause.module == s.entry_module;
    clause.function = is_entry ? clause.function : clause.module + "." + clause.function;
  }
  s.well_formed = true;
}

void parse_tir(std::string_view bytes, ParsedArtifact& out) {
  ArtifactSummary& s = out.summary;
  s.kind = ArtifactKind::Tir;
  const auto lines = split_lines(bytes);
  bool saw_header = false;
  std::string current_function;
  bool in_function = false;
  for (std::string_view raw : lines) {
    const std::string line = trim_copy(raw);
    if (line.empty()) continue;
    if (!saw_header) {
      if (line != "tir.module") {
        s.well_formed = false;
        s.detail = "TIR output does not start with tir.module";
        return;
      }
      saw_header = true;
      continue;
    }
    if (starts_with(line, "func @")) {
      const std::size_t open = line.find('(');
      const std::size_t close = line.rfind(')');
      if (open == std::string::npos || close == std::string::npos || close < open) {
        s.well_formed = false;
        s.detail = "malformed TIR function signature";
        return;
      }
      FunctionSig sig;
      sig.name = line.substr(6, open - 6);
      sig.is_public = true;
      const std::string_view params =
          std::string_view(line).substr(open + 1, close - open - 1);
      for (const std::string& part : split_top_level(params, ',')) {
        const std::string p = trim_copy(part);
        if (p.empty()) continue;
        const std::size_t colon = p.find(':');
        if (colon == std::string::npos) {
          s.well_formed = false;
          s.detail = "malformed TIR parameter";
          return;
        }
        std::string type = trim_copy(std::string_view(p).substr(colon + 1));
        const std::size_t own = type.find(" own=");
        if (own != std::string::npos) type.resize(own);
        sig.param_types.push_back(type);
      }
      const std::size_t arrow = line.find("->", close);
      if (arrow != std::string::npos) {
        std::string ret = trim_copy(std::string_view(line).substr(arrow + 2));
        if (!ret.empty() && ret.back() == '{') ret.pop_back();
        sig.return_type = trim_copy(ret);
      } else {
        sig.return_type = "void";
      }
      s.functions[sig.name] = sig;
      current_function = sig.name;
      in_function = true;
      continue;
    }
    if (in_function && line == "}") {
      in_function = false;
      current_function.clear();
      continue;
    }
    if (!in_function) continue;
    const std::size_t ob_pos = line.find("tir.verify_obligation ");
    if (ob_pos != std::string::npos) {
      const std::string_view rest = std::string_view(line).substr(ob_pos + 22);
      // Skip #id
      std::size_t pos = 0;
      if (pos < rest.size() && rest[pos] == '#') {
        ++pos;
        while (pos < rest.size() && rest[pos] >= '0' && rest[pos] <= '9') ++pos;
        while (pos < rest.size() && rest[pos] == ' ') ++pos;
      }
      ObligationRecord rec;
      rec.function = current_function;
      while (pos < rest.size() && rest[pos] != '"') {
        const std::size_t eq = rest.find('=', pos);
        if (eq == std::string_view::npos) break;
        const std::string key(rest.substr(pos, eq - pos));
        std::size_t vstart = eq + 1;
        std::size_t vend = vstart;
        while (vend < rest.size() && rest[vend] != ' ' && rest[vend] != '"') ++vend;
        const std::string value(rest.substr(vstart, vend - vstart));
        if (key == "kind") rec.kind = value;
        else if (key == "state") rec.state = value;
        else if (key == "contract") rec.contract = value;
        else if (key == "scope") rec.scope = value;
        else if (key == "trust") rec.trust = value;
        pos = vend;
        while (pos < rest.size() && rest[pos] == ' ') ++pos;
      }
      std::string raw_text;
      if (pos < rest.size() && extract_quoted(rest, pos, raw_text)) {
        rec.text = normalize_expr_impl(unescape_quoted(raw_text));
        s.obligations.push_back(std::move(rec));
      } else {
        s.well_formed = false;
        s.detail = "malformed TIR verify_obligation record";
        return;
      }
    }
    const std::size_t call_pos = line.find("tir.call @");
    if (call_pos != std::string::npos) {
      const std::size_t name_start = call_pos + 10;
      const std::size_t name_end = line.find('(', name_start);
      const std::string callee = line.substr(
          name_start, name_end == std::string::npos ? std::string::npos : name_end - name_start);
      s.calls[current_function].push_back(callee);
      if (callee == "nve.runtime_guard" || callee == "nve.reject_guard") {
        ++s.guard_counts[current_function];
        ++s.guard_callee_counts[callee];
        ++s.total_guard_calls;
      }
    }
    if (line.find("tir.drop ") != std::string::npos) {
      s.has_drop = true;
      const std::size_t release = line.find("release=");
      if (release != std::string::npos) {
        std::size_t start = release + 8;
        std::size_t end = start;
        while (end < line.size() && line[end] != ' ' && line[end] != '\t') ++end;
        if (end > start) s.drop_release_callees.push_back(line.substr(start, end - start));
      }
    }
  }
  if (!saw_header) {
    s.well_formed = false;
    s.detail = "empty TIR output";
    return;
  }
  s.well_formed = true;
}

void parse_mlir_section(std::string_view bytes, ArtifactSummary& s,
                        ParsedArtifact& out) {
  s.kind = ArtifactKind::Mlir;
  const auto lines = split_lines(bytes);
  std::string current_function;
  bool in_function = false;
  for (std::string_view raw : lines) {
    const std::string line = trim_copy(raw);
    if (line.empty() || starts_with(line, "//")) continue;
    if (line.find("NVE-MANIFEST-V5|") != std::string::npos) {
      const std::size_t start = line.find("NVE-MANIFEST-V5|");
      const std::size_t end = line.find('"', start);
      const std::string manifest = line.substr(
          start, end == std::string::npos ? std::string::npos : end - start);
      if (s.manifest.empty()) {
        s.manifest = manifest;
        std::string err;
        if (!parse_manifest(manifest, s.manifest_records, err)) {
          out.well_formed = false;
          out.error = "MLIR manifest parse failed: " + err;
          return;
        }
      }
    }
    const bool is_func_decl = starts_with(line, "func.func @") ||
                              starts_with(line, "llvm.func @") ||
                              starts_with(line, "func.func internal @") ||
                              starts_with(line, "llvm.func internal @");
    if (is_func_decl) {
      const std::size_t at = line.find('@');
      const std::size_t open = line.find('(', at);
      if (at == std::string::npos || open == std::string::npos) {
        out.well_formed = false;
        out.error = "malformed MLIR function line";
        return;
      }
      FunctionSig sig;
      sig.name = line.substr(at + 1, open - at - 1);
      sig.is_internal = line.find(" internal @") != std::string::npos;
      sig.is_public = !sig.is_internal;
      // Matching close paren.
      int depth = 0;
      std::size_t close = std::string::npos;
      for (std::size_t i = open; i < line.size(); ++i) {
        if (line[i] == '(') ++depth;
        else if (line[i] == ')') {
          --depth;
          if (depth == 0) { close = i; break; }
        }
      }
      if (close == std::string::npos) {
        out.well_formed = false;
        out.error = "unbalanced MLIR function parameters";
        return;
      }
      const std::string_view params =
          std::string_view(line).substr(open + 1, close - open - 1);
      for (const std::string& part : split_top_level(params, ',')) {
        const std::string p = trim_copy(part);
        if (p.empty()) continue;
        const std::size_t colon = p.find(':');
        if (colon == std::string::npos) {
          // MLIR declarations may use unnamed bare types such as "i32" or
          // "!llvm.ptr {llvm.nocapture}".
          sig.param_types.push_back(p);
          continue;
        }
        sig.param_types.push_back(trim_copy(std::string_view(p).substr(colon + 1)));
      }
      std::string rest = line.substr(close + 1);
      const std::size_t arrow = rest.find("->");
      if (arrow != std::string::npos) {
        std::string ret = rest.substr(arrow + 2);
        std::size_t cut = ret.size();
        const std::size_t attr = ret.find("attributes");
        const std::size_t brace = ret.find('{');
        if (attr != std::string::npos) cut = std::min(cut, attr);
        if (brace != std::string::npos) cut = std::min(cut, brace);
        ret.resize(cut);
        sig.return_type = trim_copy(ret);
      } else {
        sig.return_type = "void";
      }
      const std::size_t ob_attr = rest.find("nirqoba.nve_obligations = \"");
      if (ob_attr != std::string::npos) {
        const std::size_t q = rest.find('"', ob_attr + 26);
        const std::size_t qend = q == std::string::npos ? q : rest.find('"', q + 1);
        if (q != std::string::npos && qend != std::string::npos)
          s.function_obligation_attrs[sig.name] = rest.substr(q + 1, qend - q - 1);
      }
      // Attribute dictionaries also contain braces; only a body opener is a
      // trailing '{' on the one-line function header emitted by the compiler.
      const bool has_body = !line.empty() && line.back() == '{';
      if (has_body) {
        s.functions[sig.name] = sig;
        current_function = sig.name;
        in_function = true;
      } else {
        s.declarations[sig.name] = sig;
        current_function.clear();
        in_function = false;
      }
      continue;
    }
    if (in_function && line == "}") {
      in_function = false;
      current_function.clear();
      continue;
    }
    if (in_function) {
      // Call operations: "call @foo", "llvm.call @foo", and the LLVM dialect
      // tail-call spelling "llvm.call tail @foo".
      std::size_t call_pos = std::string::npos;
      for (std::size_t probe = line.find("call "); probe != std::string::npos;
           probe = line.find("call ", probe + 1)) {
        const bool boundary =
            probe == 0 ||
            !(std::isalnum(static_cast<unsigned char>(line[probe - 1])) ||
              line[probe - 1] == '_' || line[probe - 1] == '@');
        if (!boundary) continue;
        // For "llvm.call ", require the dialect prefix; a standalone "call"
        // can also appear inside other attribute text, so prefer "@" after
        // optional tail markers.
        std::size_t p = probe + 5;
        for (;;) {
          while (p < line.size() && line[p] == ' ') ++p;
          if (line.compare(p, 5, "tail ") == 0) { p += 5; continue; }
          if (line.compare(p, 7, "notail ") == 0) { p += 7; continue; }
          if (line.compare(p, 9, "musttail ") == 0) { p += 9; continue; }
          break;
        }
        if (p < line.size() && line[p] == '@') {
          call_pos = probe;
          break;
        }
      }
      if (call_pos != std::string::npos) {
        std::size_t pos = call_pos + 5;
        for (;;) {
          while (pos < line.size() && line[pos] == ' ') ++pos;
          if (line.compare(pos, 5, "tail ") == 0) { pos += 5; continue; }
          if (line.compare(pos, 7, "notail ") == 0) { pos += 7; continue; }
          if (line.compare(pos, 9, "musttail ") == 0) { pos += 9; continue; }
          break;
        }
        if (pos < line.size() && line[pos] == '@') {
          const std::size_t name_start = pos + 1;
          const std::size_t name_end = line.find('(', name_start);
          std::string callee = line.substr(
              name_start, name_end == std::string::npos ? std::string::npos : name_end - name_start);
          // Trim surrounding quotes for MLIR quoted symbols if present.
          if (!callee.empty() && callee.front() == '"') callee.erase(callee.begin());
          if (!callee.empty() && callee.back() == '"') callee.pop_back();
          s.calls[current_function].push_back(callee);
          if (callee == "nrq_nve_guard" || callee == "nrq_nve_reject_guard") {
            ++s.guard_counts[current_function];
            ++s.guard_callee_counts[callee];
            ++s.total_guard_calls;
          }
        }
      }
    }
  }
  s.well_formed = true;
  out.well_formed = true;
}

void parse_mlir(std::string_view bytes, ParsedArtifact& out) {
  const std::string_view unlowered_marker = "// === Unlowered MLIR (nrq dialect) ===";
  const std::string_view lowered_marker = "// === Lowered MLIR (LLVM dialect) ===";
  const std::size_t u = bytes.find(unlowered_marker);
  const std::size_t l = bytes.find(lowered_marker);
  if (u == std::string_view::npos || l == std::string_view::npos || l < u) {
    out.well_formed = false;
    out.error = "MLIR output missing unlowered/lowered sections";
    return;
  }
  const std::string_view unlowered =
      bytes.substr(u + unlowered_marker.size(), l - (u + unlowered_marker.size()));
  const std::string_view lowered = bytes.substr(l + lowered_marker.size());
  ParsedArtifact tmp;
  parse_mlir_section(unlowered, out.mlir.unlowered, tmp);
  if (!tmp.well_formed) { out.well_formed = false; out.error = tmp.error; return; }
  parse_mlir_section(lowered, out.mlir.lowered, out);
  if (!out.well_formed) return;
  out.mlir.has_unlowered = true;
  out.mlir.has_lowered = true;
  out.mlir.unlowered.well_formed = true;
  out.mlir.lowered.well_formed = true;
  out.summary = out.mlir.lowered;
  out.summary.kind = ArtifactKind::Mlir;
  out.well_formed = true;
}

bool extract_string_constant(std::string_view line, std::string& name,
                             std::string& payload) {
  const std::size_t eq = line.find(" = ");
  if (eq == std::string_view::npos) return false;
  name = trim_copy(line.substr(0, eq));
  if (name.empty() || name[0] != '@') return false;
  const std::size_t cpos = line.find("c\"", eq);
  if (cpos == std::string_view::npos) return false;
  std::string raw;
  if (!extract_quoted(line, cpos + 1, raw)) return false;
  std::string decoded;
  decoded.reserve(raw.size());
  for (std::size_t i = 0; i < raw.size(); ++i) {
    if (raw[i] == '\\' && i + 1 < raw.size()) {
      const char next = raw[i + 1];
      if (i + 2 < raw.size() && hex_digit(raw[i + 1]) >= 0 && hex_digit(raw[i + 2]) >= 0) {
        decoded.push_back(static_cast<char>((hex_digit(raw[i + 1]) << 4) | hex_digit(raw[i + 2])));
        i += 2;
        continue;
      }
      if (next == '\\') { decoded.push_back('\\'); ++i; continue; }
      if (next == '"') { decoded.push_back('"'); ++i; continue; }
      if (next == 'n') { decoded.push_back('\n'); ++i; continue; }
      decoded.push_back(next);
      ++i;
      continue;
    }
    decoded.push_back(raw[i]);
  }
  while (!decoded.empty() && decoded.back() == '\0') decoded.pop_back();
  payload = std::move(decoded);
  return true;
}

std::string extract_llvm_type_from_prefix(std::string_view prefix) {
  // The return type is the last type token before @name; attributes may appear
  // before and, rarely, after it. Walk tokens and remember the last token that
  // is a recognized IR type (or balanced aggregate).
  const std::string s = trim_copy(prefix);
  std::vector<std::string> tokens;
  std::string cur;
  int brace = 0, bracket = 0, angle = 0, paren = 0;
  for (char c : s) {
    if (c == ' ' || c == '\t') {
      if (brace == 0 && bracket == 0 && angle == 0 && paren == 0) {
        if (!cur.empty()) { tokens.push_back(cur); cur.clear(); }
      } else {
        cur.push_back(c);
      }
      continue;
    }
    if (c == '{') ++brace; else if (c == '}') --brace;
    else if (c == '[') ++bracket; else if (c == ']') --bracket;
    else if (c == '<') ++angle; else if (c == '>') --angle;
    else if (c == '(') ++paren; else if (c == ')') --paren;
    cur.push_back(c);
  }
  if (!cur.empty()) tokens.push_back(cur);
  for (auto it = tokens.rbegin(); it != tokens.rend(); ++it) {
    const std::string norm = normalize_ir_type_impl(*it);
    if (!norm.empty()) return norm;
  }
  return {};
}

void parse_llvm(std::string_view bytes, ParsedArtifact& out) {
  ArtifactSummary& s = out.summary;
  s.kind = out.kind;
  const auto lines = split_lines(bytes);
  std::string current_function;
  bool in_function = false;
  for (std::string_view raw : lines) {
    const std::string line = trim_copy(raw);
    if (line.empty() || line[0] == ';') continue;
    if (starts_with(line, "target triple = \"")) {
      const std::size_t q = line.find('"', 16);
      if (q != std::string::npos) {
        const std::size_t end = line.find('"', q + 1);
        if (end != std::string::npos) s.target_triple = line.substr(q + 1, end - q - 1);
      }
      continue;
    }
    if (line.find("NVE-MANIFEST-V5|") != std::string::npos) {
      const std::size_t start = line.find("NVE-MANIFEST-V5|");
      const std::size_t end = line.find('"', start);
      const std::string manifest = line.substr(
          start, end == std::string::npos ? std::string::npos : end - start);
      if (s.manifest.empty()) {
        s.manifest = manifest;
        std::string err;
        if (!parse_manifest(manifest, s.manifest_records, err)) {
          out.well_formed = false;
          out.error = "LLVM manifest parse failed: " + err;
          return;
        }
      }
      continue;
    }
    if (line.find("nrqoba.target.triple") != std::string::npos) {
      const std::size_t marker = line.find("!\"nrqoba.target.triple\"");
      const std::size_t q = marker == std::string::npos ? marker : line.find("!\"", marker + 22);
      if (q != std::string::npos) {
        const std::size_t start = q + 2;
        const std::size_t end = line.find('"', start);
        if (end != std::string::npos) s.target_meta_triple = line.substr(start, end - start);
      }
    }
    if (starts_with(line, "define ") || starts_with(line, "declare ")) {
      const bool is_define = starts_with(line, "define ");
      const std::size_t at = line.find(" @");
      if (at == std::string::npos) {
        out.well_formed = false;
        out.error = "malformed LLVM function header";
        return;
      }
      const std::size_t open = line.find('(', at);
      if (open == std::string::npos) {
        out.well_formed = false;
        out.error = "malformed LLVM function header";
        return;
      }
      FunctionSig sig;
      sig.name = line.substr(at + 2, open - (at + 2));
      sig.is_extern = !is_define;
      sig.is_internal = line.find(" internal ") != std::string::npos ||
                        line.find(" private ") != std::string::npos;
      sig.is_public = !sig.is_extern && !sig.is_internal;
      const std::string_view prefix =
          std::string_view(line).substr(is_define ? 7 : 8, at - (is_define ? 7 : 8));
      // Extract calling convention token if present.
      {
        std::istringstream iss{std::string(prefix)};
        std::string token;
        while (iss >> token) {
          if (token == "ccc" || token == "fastcc" || token == "coldcc" ||
              token == "ghccc" || token == "x86_stdcallcc" || token == "x86_fastcallcc" ||
              token == "x86_thiscallcc" || token == "x86_vectorcallcc" ||
              token == "win64cc" || token == "swiftcc" || token == "tailcc") {
            sig.calling_convention = token;
          }
        }
      }
      sig.return_type = extract_llvm_type_from_prefix(prefix);
      if (sig.return_type.empty()) {
        out.supported = false;
        out.error = "unsupported LLVM return type";
      }
      // Matching close paren.
      int depth = 0;
      std::size_t close = std::string::npos;
      for (std::size_t i = open; i < line.size(); ++i) {
        if (line[i] == '(') ++depth;
        else if (line[i] == ')') {
          --depth;
          if (depth == 0) { close = i; break; }
        }
      }
      if (close == std::string::npos) {
        out.well_formed = false;
        out.error = "unbalanced LLVM parameter list";
        return;
      }
      const std::string_view params =
          std::string_view(line).substr(open + 1, close - open - 1);
      for (const std::string& part : split_top_level(params, ',')) {
        const std::string p = trim_copy(part);
        if (p.empty()) continue;
        if (p.find("...") != std::string::npos) {
          out.supported = false;
          out.error = "variadic LLVM function unsupported";
          continue;
        }
        // Type is the leading token; aggregate types keep internal spaces.
        std::string type_token;
        int b = 0, k = 0, a = 0;
        for (std::size_t i = 0; i < p.size(); ++i) {
          const char c = p[i];
          if (c == ' ' && b == 0 && k == 0 && a == 0) break;
          if (c == '{') ++b; else if (c == '}') --b;
          else if (c == '[') ++k; else if (c == ']') --k;
          else if (c == '<') ++a; else if (c == '>') --a;
          type_token.push_back(c);
        }
        sig.param_types.push_back(type_token);
      }
      if (is_define) {
        s.functions[sig.name] = sig;
        current_function = sig.name;
        in_function = true;
      } else {
        s.declarations[sig.name] = sig;
        current_function.clear();
        in_function = false;
      }
      continue;
    }
    if (in_function && line == "}") {
      in_function = false;
      current_function.clear();
      continue;
    }
    if (in_function) {
      // Call sites: "call", "tail call", etc. followed later by @callee(.
      const std::size_t call_pos = line.find("call ");
      if (call_pos != std::string::npos) {
        const std::size_t at = line.find('@', call_pos + 5);
        const std::size_t open = at == std::string::npos ? at : line.find('(', at);
        if (at != std::string::npos && open != std::string::npos) {
          const std::string callee = line.substr(at + 1, open - at - 1);
          s.calls[current_function].push_back(callee);
          if (callee == "nrq_nve_guard" || callee == "nrq_nve_reject_guard") {
            ++s.guard_counts[current_function];
            ++s.guard_callee_counts[callee];
            ++s.total_guard_calls;
          }
        }
      }
    }
    if (line.find("private constant [") != std::string::npos ||
        line.find("constant [") != std::string::npos) {
      std::string global_name, payload;
      if (extract_string_constant(line, global_name, payload)) {
        s.string_constants[global_name] = payload;
        if (payload.find("kind=") != std::string::npos)
          s.guard_strings.push_back(payload);
      }
    }
  }
  s.well_formed = true;
}

void parse_coff(std::string_view bytes, ParsedArtifact& out,
                const TVLimits& limits) {
  ArtifactSummary& s = out.summary;
  s.kind = ArtifactKind::Object;
  if (bytes.size() < 20) {
    out.well_formed = false;
    out.error = "COFF object too small";
    return;
  }
  s.machine = read_u16(bytes, 0);
  const std::uint16_t section_count = read_u16(bytes, 2);
  const std::uint32_t sym_ptr = read_u32(bytes, 8);
  const std::uint32_t sym_count = read_u32(bytes, 12);
  const std::uint16_t opt_size = read_u16(bytes, 16);
  if (section_count > 4096) {
    out.well_formed = false;
    out.error = "COFF section count implausible";
    return;
  }
  const std::size_t sections_offset = 20u + opt_size;
  if (sections_offset > bytes.size() ||
      section_count > (bytes.size() - sections_offset) / 40u) {
    out.well_formed = false;
    out.error = "COFF section table out of bounds";
    return;
  }
  for (std::uint16_t i = 0; i < section_count; ++i) {
    const std::size_t off = sections_offset + static_cast<std::size_t>(i) * 40u;
    const std::uint32_t raw_size = read_u32(bytes, off + 16);
    const std::uint32_t raw_ptr = read_u32(bytes, off + 20);
    if (raw_size != 0 &&
        (raw_ptr > bytes.size() ||
         static_cast<std::size_t>(raw_size) > bytes.size() - raw_ptr)) {
      out.well_formed = false;
      out.error = "COFF section raw data out of bounds";
      return;
    }
  }
  if (sym_ptr == 0 && sym_count == 0) {
    // Valid COFF with no symbols; symbol checks will fail closed.
  } else {
    if (sym_count > limits.max_symbols) {
      out.resource_limit = true;
      out.error = "COFF symbol count exceeds limit";
      return;
    }
    if (sym_ptr == 0 || sym_ptr > bytes.size() ||
        sym_count > (bytes.size() - sym_ptr) / 18u) {
      out.well_formed = false;
      out.error = "COFF symbol table out of bounds";
      return;
    }
    const std::size_t sym_end = static_cast<std::size_t>(sym_ptr) +
                                static_cast<std::size_t>(sym_count) * 18u;
    const std::size_t str_start = sym_end;
    if (bytes.size() - str_start < 4) {
      out.well_formed = false;
      out.error = "COFF string table header out of bounds";
      return;
    }
    const std::uint32_t str_size = read_u32(bytes, str_start);
    if (str_size < 4 || static_cast<std::size_t>(str_size) > bytes.size() - str_start) {
      out.well_formed = false;
      out.error = "COFF string table out of bounds";
      return;
    }
    for (std::uint32_t i = 0; i < sym_count;) {
      const std::size_t off = static_cast<std::size_t>(sym_ptr) +
                              static_cast<std::size_t>(i) * 18u;
      if (off > bytes.size() || bytes.size() - off < 18) {
        out.well_formed = false;
        out.error = "COFF symbol entry out of bounds";
        return;
      }
      const std::string_view raw_name = bytes.substr(off, 8);
      std::string name;
      if (raw_name.size() >= 4 && raw_name[0] == 0 && raw_name[1] == 0 &&
          raw_name[2] == 0 && raw_name[3] == 0) {
        const std::uint32_t name_off = read_u32(bytes, off + 4);
        if (name_off < 4 || name_off >= str_size ||
            name_off >= bytes.size() - str_start) {
          out.well_formed = false;
          out.error = "COFF long symbol name out of bounds";
          return;
        }
        const std::size_t start = str_start + name_off;
        std::size_t end = start;
        while (end < str_start + str_size && end < bytes.size() && bytes[end] != '\0') ++end;
        name = std::string(bytes.substr(start, end - start));
      } else {
        std::size_t end = 0;
        while (end < 8 && raw_name[end] != '\0') ++end;
        name = std::string(raw_name.substr(0, end));
      }
      const std::int16_t section = read_i16(bytes, off + 12);
      const unsigned char storage_class = static_cast<unsigned char>(bytes[off + 16]);
      const unsigned char aux = static_cast<unsigned char>(bytes[off + 17]);
      if (storage_class == 2 && !name.empty()) {
        if (section == 0) s.undefined_symbols.insert(name);
        else s.defined_symbols.insert(name);
      }
      if (aux > 0 && static_cast<std::uint64_t>(i) + 1u + aux > sym_count) {
        out.well_formed = false;
        out.error = "COFF auxiliary symbol count overflow";
        return;
      }
      i += 1u + aux;
    }
  }
  // Extract printable guard metadata markers from raw object bytes.
  for (std::size_t pos = 0; (pos = bytes.find("kind=", pos)) != std::string_view::npos; ++pos) {
    const std::size_t end = bytes.find('\0', pos);
    if (end == std::string_view::npos || end - pos > 1024) continue;
    const std::string candidate(bytes.substr(pos, end - pos));
    if (candidate.find("condition=") != std::string::npos)
      s.guard_markers.push_back(candidate);
  }
  s.well_formed = true;
}

void parse_pe(std::string_view bytes, ParsedArtifact& out) {
  ArtifactSummary& s = out.summary;
  s.kind = ArtifactKind::Executable;
  if (bytes.size() < 64 || bytes.substr(0, 2) != "MZ") {
    out.well_formed = false;
    out.error = "executable missing MZ header";
    return;
  }
  const std::uint32_t pe_off = read_u32(bytes, 0x3c);
  if (static_cast<std::size_t>(pe_off) + 24 > bytes.size() ||
      bytes.substr(pe_off, 4) != std::string_view("PE\0\0", 4)) {
    out.well_formed = false;
    out.error = "executable missing PE signature";
    return;
  }
  s.machine = read_u16(bytes, pe_off + 4);
  const std::uint16_t section_count = read_u16(bytes, pe_off + 6);
  const std::uint16_t opt_size = read_u16(bytes, pe_off + 20);
  const std::size_t opt_off = pe_off + 24;
  if (opt_size < 112 || opt_off + opt_size > bytes.size()) {
    out.well_formed = false;
    out.error = "PE optional header out of bounds";
    return;
  }
  const std::uint16_t magic = read_u16(bytes, opt_off);
  if (magic != 0x20b) {
    out.well_formed = false;
    out.error = "PE image is not PE32+";
    return;
  }
  const std::uint32_t entry_rva = read_u32(bytes, opt_off + 16);
  if (section_count == 0 || section_count > 96) {
    out.well_formed = false;
    out.error = "PE section count invalid";
    return;
  }
  const std::size_t sections_off = opt_off + opt_size;
  if (sections_off > bytes.size() ||
      section_count > (bytes.size() - sections_off) / 40u) {
    out.well_formed = false;
    out.error = "PE section table out of bounds";
    return;
  }
  bool entry_in_exec = false;
  for (std::uint16_t i = 0; i < section_count; ++i) {
    const std::size_t off = sections_off + static_cast<std::size_t>(i) * 40u;
    const std::uint32_t virtual_size = read_u32(bytes, off + 8);
    const std::uint32_t virtual_addr = read_u32(bytes, off + 12);
    const std::uint32_t raw_size = read_u32(bytes, off + 16);
    const std::uint32_t raw_ptr = read_u32(bytes, off + 20);
    const std::uint32_t characteristics = read_u32(bytes, off + 36);
    if (raw_size != 0 &&
        (raw_ptr > bytes.size() ||
         static_cast<std::size_t>(raw_size) > bytes.size() - raw_ptr)) {
      out.well_formed = false;
      out.error = "PE section raw data out of bounds";
      return;
    }
    const std::uint32_t span = std::max(virtual_size, raw_size);
    // Widen before adding so a section ending past 4 GiB cannot wrap.
    const std::uint64_t section_start = virtual_addr;
    const std::uint64_t section_end = section_start + span;
    if ((characteristics & 0x20000000u) != 0 &&
        entry_rva >= section_start && entry_rva < section_end)
      entry_in_exec = true;
  }
  s.pe_entry_in_executable = entry_in_exec;
  for (std::size_t pos = 0; (pos = bytes.find("kind=", pos)) != std::string_view::npos; ++pos) {
    const std::size_t end = bytes.find('\0', pos);
    if (end == std::string_view::npos || end - pos > 1024) continue;
    const std::string candidate(bytes.substr(pos, end - pos));
    if (candidate.find("condition=") != std::string::npos)
      s.guard_markers.push_back(candidate);
  }
  s.well_formed = true;
}

}  // namespace

bool parse_artifact(ArtifactKind kind, std::string_view bytes,
                    const TVLimits& limits, ParsedArtifact& out) {
  out = ParsedArtifact{};
  out.kind = kind;
  out.summary.kind = kind;
  if (bytes.size() > limits.max_artifact_bytes) {
    out.resource_limit = true;
    out.error = "artifact exceeds max_artifact_bytes";
    return false;
  }
  // Textual artifacts are line-oriented canonical compiler output. An embedded
  // NUL byte cannot be represented safely by line/string parsers or downstream
  // C consumers, so reject it instead of parsing a truncated prefix.
  if (kind != ArtifactKind::Object && kind != ArtifactKind::Executable &&
      bytes.find('\0') != std::string_view::npos) {
    out.well_formed = false;
    out.supported = false;
    out.error = "artifact contains embedded NUL byte";
    return false;
  }
  switch (kind) {
  case ArtifactKind::Ast: parse_ast(bytes, out); break;
  case ArtifactKind::Tir: parse_tir(bytes, out); break;
  case ArtifactKind::Mlir: parse_mlir(bytes, out); break;
  case ArtifactKind::LlvmRaw:
  case ArtifactKind::LlvmOptimized: parse_llvm(bytes, out); break;
  case ArtifactKind::Object: parse_coff(bytes, out, limits); break;
  case ArtifactKind::Executable: parse_pe(bytes, out); break;
  }
  // The format parsers record well-formedness in the summary; lift it to the
  // parsed-artifact level so the checker sees the parser verdict.
  if (kind != ArtifactKind::Mlir) {
    out.well_formed = out.summary.well_formed;
    if (!out.well_formed && out.error.empty()) out.error = out.summary.detail;
  }
  if (out.resource_limit) return false;
  if (out.well_formed) {
    const auto count_for_resource = [&]() -> const ArtifactSummary* {
      if (kind == ArtifactKind::Mlir) {
        if (out.mlir.has_lowered && out.mlir.lowered.well_formed)
          return &out.mlir.lowered;
        return nullptr;
      }
      return &out.summary;
    };
    const ArtifactSummary* s = count_for_resource();
    if (s) {
      if (s->functions.size() > limits.max_functions ||
          s->obligations.size() > limits.max_obligations ||
          s->manifest_records.size() > limits.max_obligations ||
          s->defined_symbols.size() + s->undefined_symbols.size() > limits.max_symbols ||
          s->manifest.size() > limits.max_manifest_bytes) {
        out.resource_limit = true;
        out.well_formed = false;
        out.error = "artifact summary exceeds resource limits";
        return false;
      }
    }
  }
  return out.well_formed && out.supported;
}

}  // namespace nirq::nve::tv
