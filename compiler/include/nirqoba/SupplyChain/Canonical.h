// Supply-chain canonical metadata format (S6, 1.262-beta).
//
// Versioned, LF-terminated, percent-encoded key/value documents with a
// SHA-256 integrity footer. The footer detects accidental corruption and
// unsigned edits; it is not a signature and does not establish authenticity.
// Strict parsing rejects CR/NUL bytes, non-canonical percent encoding,
// duplicate scalar fields, unknown fields and unbounded input.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace nirq::supplychain {

inline constexpr std::size_t kMaxCanonicalBytes = 8u * 1024u * 1024u;
inline constexpr std::size_t kMaxCanonicalLines = 131072u;
inline constexpr std::size_t kMaxCanonicalLineBytes = 16384u;
inline constexpr std::size_t kMaxCanonicalFields = 200000u;

// Canonical uppercase percent-encoding shared with the NVE metadata formats.
std::string percent_encode(std::string_view input);
bool percent_decode(std::string_view input, std::string& out);
bool is_sha256_hex(std::string_view text);
bool is_valid_key(std::string_view key);
bool is_valid_identifier(std::string_view text);

// Encodes each component and joins them with '|'. Because the encoding makes
// '|' impossible inside a component, splitting the encoded value is
// unambiguous.
std::string join_components(const std::vector<std::string_view>& components);
bool split_components(std::string_view encoded,
                      std::vector<std::string>& decoded_components,
                      std::string& error);

class CanonicalWriter {
 public:
  explicit CanonicalWriter(std::string_view header);

  // Adds a raw value; it is percent-encoded on output.
  bool add(std::string_view key, std::string_view value);
  // Adds an already composite-encoded value (see join_components).
  bool add_encoded(std::string_view key, std::string_view encoded_value);

  bool ok() const { return ok_; }
  // Appends the integrity footer over every preceding line.
  std::string finish() const;
  const std::string& body_without_footer() const { return body_; }

 private:
  std::string header_;
  std::string body_;
  bool ok_ = true;
};

// A parsed canonical document. Scalar values are decoded; encoded values are
// retained for composite fields.
class CanonicalObject {
 public:
  bool parse(std::string_view text, std::string_view expected_header,
             const std::set<std::string>& allowed_keys, std::string& error);

  bool empty() const { return fields_.empty(); }
  bool has(std::string_view key) const;

  bool required(std::string_view key, std::string& decoded,
                std::string& error) const;
  bool required_encoded(std::string_view key, std::string& encoded,
                        std::string& error) const;
  bool optional(std::string_view key, std::string& decoded, bool& present,
                std::string& error) const;
  bool optional_encoded(std::string_view key, std::string& encoded,
                        bool& present, std::string& error) const;
  bool list(std::string_view key, std::vector<std::string>& decoded,
            std::string& error) const;
  bool list_encoded(std::string_view key, std::vector<std::string>& encoded,
                    std::string& error) const;

  // Returns the canonical text of the parsed document (including footer).
  const std::string& canonical_text() const { return canonical_text_; }
  const std::string& header() const { return header_; }

 private:
  std::string header_;
  std::string canonical_text_;
  std::map<std::string, std::pair<std::vector<std::string>, std::vector<std::string>>>
      fields_;
};

bool parse_uint64_decimal(std::string_view text, std::uint64_t& out);
bool parse_bool_token(std::string_view text, bool& out);
bool is_known_state_token(std::string_view text);

}  // namespace nirq::supplychain
