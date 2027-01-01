#include "nirqoba/SupplyChain/Canonical.h"

#include <algorithm>
#include <cctype>
#include <limits>
#include <utility>

#include "nirqoba/NVE/FfiTrust.h"
#include "nirqoba/NVE/ProofCrypto.h"

namespace nirq::supplychain {
namespace {

using nirq::nve::ffi::is_lower_hex_sha256;
using nirq::nve::ffi::percent_decode_canonical;
using nirq::nve::ffi::percent_encode_canonical;
using nirq::nve::proof::constant_time_equal;
using nirq::nve::proof::sha256_hex;

bool valid_header(std::string_view header) {
  if (header.empty() || header.size() > 64) return false;
  for (char ch : header) {
    if (!((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
          ch == '-')) {
      return false;
    }
  }
  return true;
}

}  // namespace

std::string percent_encode(std::string_view input) {
  return percent_encode_canonical(input);
}

bool percent_decode(std::string_view input, std::string& out) {
  return percent_decode_canonical(input, out);
}

bool is_sha256_hex(std::string_view text) { return is_lower_hex_sha256(text); }

bool is_valid_key(std::string_view key) {
  if (key.empty() || key.size() > 96) return false;
  for (char ch : key) {
    if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') ||
          ch == '.' || ch == '_' || ch == '-')) {
      return false;
    }
  }
  return true;
}

bool is_valid_identifier(std::string_view text) {
  if (text.empty() || text.size() > 128) return false;
  for (char ch : text) {
    if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
          (ch >= '0' && ch <= '9') || ch == '.' || ch == '_' || ch == '-' ||
          ch == '+' || ch == ':')) {
      return false;
    }
  }
  return true;
}

std::string join_components(const std::vector<std::string_view>& components) {
  std::string out;
  for (std::size_t i = 0; i < components.size(); ++i) {
    if (i != 0) out.push_back('|');
    out += percent_encode(components[i]);
  }
  return out;
}

bool split_components(std::string_view encoded,
                      std::vector<std::string>& decoded_components,
                      std::string& error) {
  decoded_components.clear();
  if (encoded.empty()) {
    error = "empty composite value";
    return false;
  }
  std::size_t start = 0;
  while (true) {
    const std::size_t bar = encoded.find('|', start);
    const std::string_view piece =
        bar == std::string_view::npos ? encoded.substr(start)
                                      : encoded.substr(start, bar - start);
    std::string decoded;
    if (!percent_decode(piece, decoded)) {
      error = "non-canonical percent-encoding in composite value";
      return false;
    }
    if (percent_encode(decoded) != piece) {
      error = "non-canonical composite component encoding";
      return false;
    }
    decoded_components.push_back(std::move(decoded));
    if (bar == std::string_view::npos) break;
    start = bar + 1;
    if (start > encoded.size()) {
      error = "trailing composite delimiter";
      return false;
    }
  }
  return true;
}

CanonicalWriter::CanonicalWriter(std::string_view header) {
  if (!valid_header(header)) {
    ok_ = false;
    return;
  }
  header_ = std::string(header) + "\n";
}

bool CanonicalWriter::add(std::string_view key, std::string_view value) {
  if (!ok_) return false;
  if (!is_valid_key(key) || value.size() > kMaxCanonicalLineBytes) {
    ok_ = false;
    return false;
  }
  const std::string encoded = percent_encode(value);
  return add_encoded(key, encoded);
}

bool CanonicalWriter::add_encoded(std::string_view key,
                                  std::string_view encoded_value) {
  if (!ok_) return false;
  if (!is_valid_key(key) || encoded_value.size() > kMaxCanonicalLineBytes) {
    ok_ = false;
    return false;
  }
  // The parser bounds the complete line, including key and '='. Enforce the
  // same total here so a writer cannot emit a document it cannot parse.
  const std::size_t line_bytes = key.size() + 1u + encoded_value.size();
  if (line_bytes > kMaxCanonicalLineBytes) {
    ok_ = false;
    return false;
  }
  // Validate canonical encoding of the supplied text before writing it.
  // Raw '|' characters are composite delimiters; each component must decode
  // and re-encode byte-identically.
  std::size_t component_start = 0;
  while (component_start <= encoded_value.size()) {
    const std::size_t bar = encoded_value.find('|', component_start);
    const std::string_view piece =
        bar == std::string_view::npos
            ? encoded_value.substr(component_start)
            : encoded_value.substr(component_start, bar - component_start);
    std::string decoded;
    if (!percent_decode(piece, decoded) || percent_encode(decoded) != piece) {
      ok_ = false;
      return false;
    }
    if (bar == std::string_view::npos) break;
    component_start = bar + 1;
  }
  // Account for the newline after this line and the exact integrity footer
  // ("integrity_sha256=" + 64 hex digits + newline) so finish() always
  // produces a document within kMaxCanonicalBytes.
  constexpr std::size_t kFooterBytes = 17u + 64u + 1u;
  const std::size_t used = header_.size() + body_.size();
  if (used > kMaxCanonicalBytes ||
      line_bytes + 1u + kFooterBytes > kMaxCanonicalBytes - used) {
    ok_ = false;
    return false;
  }
  body_ += key;
  body_.push_back('=');
  body_ += encoded_value;
  body_.push_back('\n');
  return true;
}

std::string CanonicalWriter::finish() const {
  if (!ok_) return {};
  const std::string material = header_ + body_;
  return material + "integrity_sha256=" + sha256_hex(material) + "\n";
}

bool CanonicalObject::parse(std::string_view text,
                            std::string_view expected_header,
                            const std::set<std::string>& allowed_keys,
                            std::string& error) {
  fields_.clear();
  header_.clear();
  canonical_text_.clear();
  if (text.empty() || text.size() > kMaxCanonicalBytes) {
    error = "canonical document is empty or exceeds the size limit";
    return false;
  }
  if (text.find('\r') != std::string_view::npos ||
      text.find('\0') != std::string_view::npos) {
    error = "canonical document contains CR or NUL";
    return false;
  }
  if (text.back() != '\n') {
    error = "canonical document is not LF-terminated";
    return false;
  }

  std::vector<std::string_view> lines;
  lines.reserve(32);
  std::size_t start = 0;
  while (start < text.size()) {
    const std::size_t newline = text.find('\n', start);
    if (newline == std::string_view::npos) {
      error = "malformed canonical document line ending";
      return false;
    }
    if (newline - start > kMaxCanonicalLineBytes) {
      error = "canonical document line exceeds the length limit";
      return false;
    }
    lines.push_back(text.substr(start, newline - start));
    if (lines.size() > kMaxCanonicalLines) {
      error = "canonical document exceeds the line limit";
      return false;
    }
    start = newline + 1;
  }
  if (lines.size() < 2) {
    error = "canonical document lacks a header or integrity footer";
    return false;
  }
  if (lines.front() != expected_header) {
    error = "unexpected canonical document header";
    return false;
  }
  header_ = std::string(lines.front());

  const std::string_view footer = lines.back();
  const std::string_view footer_prefix = "integrity_sha256=";
  if (footer.size() != footer_prefix.size() + 64 ||
      footer.substr(0, footer_prefix.size()) != footer_prefix ||
      !is_sha256_hex(footer.substr(footer_prefix.size()))) {
    error = "missing or malformed integrity footer";
    return false;
  }
  const std::size_t footer_offset =
      text.size() - (footer.size() + 1);
  const std::string computed = sha256_hex(text.substr(0, footer_offset));
  if (!constant_time_equal(computed, footer.substr(footer_prefix.size()))) {
    error = "integrity footer does not match the document content";
    return false;
  }

  for (std::size_t i = 1; i + 1 < lines.size(); ++i) {
    const std::string_view line = lines[i];
    const std::size_t equals = line.find('=');
    if (equals == std::string_view::npos || equals == 0) {
      error = "canonical line has no 'key=value' form";
      return false;
    }
    const std::string_view key = line.substr(0, equals);
    const std::string_view encoded = line.substr(equals + 1);
    if (!is_valid_key(key)) {
      error = "invalid canonical field key";
      return false;
    }
    if (!allowed_keys.count(std::string(key))) {
      error = "unknown canonical field '" + std::string(key) + "'";
      return false;
    }
    // Raw '|' separates canonically encoded components. Decode each component
    // and re-encode it to reject non-canonical escapes; keep '|' in the decoded
    // form so composite readers can split on it.
    std::string decoded;
    std::size_t component_start = 0;
    bool encoding_ok = true;
    while (component_start <= encoded.size()) {
      const std::size_t bar = encoded.find('|', component_start);
      const std::string_view piece =
          bar == std::string_view::npos
              ? encoded.substr(component_start)
              : encoded.substr(component_start, bar - component_start);
      std::string piece_decoded;
      if (!percent_decode(piece, piece_decoded) ||
          percent_encode(piece_decoded) != piece) {
        encoding_ok = false;
        break;
      }
      if (!decoded.empty() || component_start != 0) decoded.push_back('|');
      decoded += piece_decoded;
      if (bar == std::string_view::npos) break;
      if (bar + 1 == encoded.size()) {
        // A trailing delimiter is a canonical empty final component only if it
        // was produced by join_components; accept it and stop.
        decoded.push_back('|');
        break;
      }
      component_start = bar + 1;
    }
    if (!encoding_ok) {
      error = "non-canonical percent-encoding in '" + std::string(key) + "'";
      return false;
    }
    if (fields_.size() > kMaxCanonicalFields) {
      error = "canonical document exceeds the field limit";
      return false;
    }
    auto& entry = fields_[std::string(key)];
    entry.first.emplace_back(encoded);
    entry.second.push_back(std::move(decoded));
  }
  canonical_text_ = std::string(text);
  return true;
}

bool CanonicalObject::has(std::string_view key) const {
  return fields_.find(std::string(key)) != fields_.end();
}

bool CanonicalObject::required(std::string_view key, std::string& decoded,
                               std::string& error) const {
  bool present = false;
  if (!optional(key, decoded, present, error)) return false;
  if (!present) {
    error = "missing required field '" + std::string(key) + "'";
    return false;
  }
  return true;
}

bool CanonicalObject::optional(std::string_view key, std::string& decoded,
                               bool& present, std::string& error) const {
  present = false;
  const auto it = fields_.find(std::string(key));
  if (it == fields_.end()) return true;
  if (it->second.second.size() != 1) {
    error = "field '" + std::string(key) + "' must appear exactly once";
    return false;
  }
  present = true;
  decoded = it->second.second.front();
  return true;
}

bool CanonicalObject::required_encoded(std::string_view key,
                                       std::string& encoded,
                                       std::string& error) const {
  bool present = false;
  if (!optional_encoded(key, encoded, present, error)) return false;
  if (!present) {
    error = "missing required field '" + std::string(key) + "'";
    return false;
  }
  return true;
}

bool CanonicalObject::optional_encoded(std::string_view key,
                                       std::string& encoded, bool& present,
                                       std::string& error) const {
  present = false;
  const auto it = fields_.find(std::string(key));
  if (it == fields_.end()) return true;
  if (it->second.first.size() != 1) {
    error = "field '" + std::string(key) + "' must appear exactly once";
    return false;
  }
  present = true;
  encoded = it->second.first.front();
  return true;
}

bool CanonicalObject::list(std::string_view key,
                           std::vector<std::string>& decoded,
                           std::string& error) const {
  decoded.clear();
  const auto it = fields_.find(std::string(key));
  if (it == fields_.end()) return true;
  decoded = it->second.second;
  if (decoded.size() > kMaxCanonicalFields) {
    error = "field '" + std::string(key) + "' exceeds the entry limit";
    return false;
  }
  return true;
}

bool CanonicalObject::list_encoded(std::string_view key,
                                   std::vector<std::string>& encoded,
                                   std::string& error) const {
  encoded.clear();
  const auto it = fields_.find(std::string(key));
  if (it == fields_.end()) return true;
  encoded = it->second.first;
  if (encoded.size() > kMaxCanonicalFields) {
    error = "field '" + std::string(key) + "' exceeds the entry limit";
    return false;
  }
  return true;
}

bool parse_uint64_decimal(std::string_view text, std::uint64_t& out) {
  if (text.empty() || text.size() > 20) return false;
  std::uint64_t value = 0;
  for (char ch : text) {
    if (ch < '0' || ch > '9') return false;
    const std::uint64_t digit = static_cast<std::uint64_t>(ch - '0');
    if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10) {
      return false;
    }
    value = value * 10 + digit;
  }
  out = value;
  return true;
}

bool parse_bool_token(std::string_view text, bool& out) {
  if (text == "true") {
    out = true;
    return true;
  }
  if (text == "false") {
    out = false;
    return true;
  }
  return false;
}

bool is_known_state_token(std::string_view text) {
  return text == "present" || text == "unavailable" || text == "unknown" ||
         text == "not-applicable" || text == "unsupported";
}

}  // namespace nirq::supplychain
