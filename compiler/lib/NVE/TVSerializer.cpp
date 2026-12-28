#include "nirqoba/NVE/TVSerializer.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <limits>
#include <set>

#include "nirqoba/NVE/ProofCrypto.h"

namespace nirq::nve::tv {
namespace {

bool is_unreserved(unsigned char ch) {
  return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
         (ch >= '0' && ch <= '9') || ch == '_' || ch == '.' || ch == '-';
}

int hex_value(char ch) {
  if (ch >= '0' && ch <= '9') return ch - '0';
  if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
  return -1;
}

bool valid_utf8(std::string_view text) {
  std::size_t i = 0;
  while (i < text.size()) {
    const unsigned char c = static_cast<unsigned char>(text[i]);
    if (c < 0x80) {
      if (c < 0x20 || c == 0x7f) return false;
      ++i;
      continue;
    }
    std::size_t len = 0;
    std::uint32_t cp = 0;
    if ((c & 0xe0) == 0xc0) { len = 2; cp = c & 0x1f; }
    else if ((c & 0xf0) == 0xe0) { len = 3; cp = c & 0x0f; }
    else if ((c & 0xf8) == 0xf0) { len = 4; cp = c & 0x07; }
    else return false;
    if (i + len > text.size()) return false;
    for (std::size_t k = 1; k < len; ++k) {
      const unsigned char cc = static_cast<unsigned char>(text[i + k]);
      if ((cc & 0xc0) != 0x80) return false;
      cp = (cp << 6) | (cc & 0x3f);
    }
    if ((len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) ||
        (len == 4 && cp < 0x10000) || cp > 0x10ffff ||
        (cp >= 0xd800 && cp <= 0xdfff))
      return false;
    i += len;
  }
  return true;
}

bool parse_u64(std::string_view text, std::uint64_t& out) {
  if (text.empty()) return false;
  if (text.size() > 1 && text[0] == '0') return false;
  for (char ch : text) {
    if (ch < '0' || ch > '9') return false;
  }
  unsigned long long value = 0;
  const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
  if (result.ec != std::errc() || result.ptr != text.data() + text.size())
    return false;
  out = static_cast<std::uint64_t>(value);
  return true;
}

bool split_next_line(std::string_view body, std::size_t& cursor,
                     std::string_view& line) {
  if (cursor >= body.size()) return false;
  const std::size_t lf = body.find('\n', cursor);
  if (lf == std::string_view::npos) return false;
  line = body.substr(cursor, lf - cursor);
  cursor = lf + 1;
  return true;
}

bool parse_hex_sha(std::string_view text, std::string& out) {
  if (!is_sha256_hex(text)) return false;
  out.assign(text.begin(), text.end());
  return true;
}

}  // namespace

std::string percent_encode(std::string_view value) {
  static const char* hex = "0123456789ABCDEF";
  std::string out;
  out.reserve(value.size());
  for (unsigned char ch : value) {
    if (is_unreserved(ch)) {
      out.push_back(static_cast<char>(ch));
    } else {
      out.push_back('%');
      out.push_back(hex[(ch >> 4) & 0xf]);
      out.push_back(hex[ch & 0xf]);
    }
  }
  return out;
}

bool percent_decode_canonical(std::string_view encoded, std::string& out,
                              std::string& error) {
  std::string decoded;
  decoded.reserve(encoded.size());
  for (std::size_t i = 0; i < encoded.size(); ) {
    const unsigned char ch = static_cast<unsigned char>(encoded[i]);
    if (ch == '%') {
      if (i + 2 >= encoded.size()) {
        error = "truncated percent escape";
        return false;
      }
      const int hi = hex_value(encoded[i + 1]);
      const int lo2 = hex_value(encoded[i + 2]);
      if (hi < 0 || lo2 < 0 || (encoded[i + 1] >= 'a' && encoded[i + 1] <= 'f') ||
          (encoded[i + 2] >= 'a' && encoded[i + 2] <= 'f')) {
        error = "invalid or noncanonical percent escape";
        return false;
      }
      const unsigned char byte = static_cast<unsigned char>((hi << 4) | lo2);
      if (is_unreserved(byte)) {
        error = "percent-encoded unreserved byte";
        return false;
      }
      decoded.push_back(static_cast<char>(byte));
      i += 3;
    } else {
      if (!is_unreserved(ch)) {
        error = "noncanonical literal byte";
        return false;
      }
      decoded.push_back(static_cast<char>(ch));
      ++i;
    }
  }
  if (!valid_utf8(decoded)) {
    error = "decoded string contains control bytes or invalid UTF-8";
    return false;
  }
  out = std::move(decoded);
  return true;
}

bool is_sha256_hex(std::string_view value) {
  if (value.size() != 64) return false;
  for (char ch : value) {
    if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) return false;
  }
  return true;
}

std::string spec_sha256(std::string_view spec_record_bytes) {
  return proof::sha256_hex(spec_record_bytes);
}

std::string serialize_bundle_body(const TVBundle& bundle) {
  std::string out;
  out += kBundleFormatVersion;
  out += "\n";
  out += "transformation=";
  out += transformation_name(bundle.transformation);
  out += "\n";
  out += "transform_version=";
  out += std::to_string(bundle.transform_version);
  out += "\n";
  out += "spec_id=";
  out += percent_encode(bundle.spec_id);
  out += "\n";
  out += "spec_sha256=";
  out += bundle.spec_sha256;
  out += "\n";
  out += "producer_kind=";
  out += percent_encode(bundle.producer_kind);
  out += "\n";
  out += "input_kind=";
  out += artifact_kind_name(bundle.input.kind);
  out += "\n";
  out += "input_sha256=";
  out += bundle.input.sha256;
  out += "\n";
  out += "input_size=";
  out += std::to_string(bundle.input.size);
  out += "\n";
  out += "output_kind=";
  out += artifact_kind_name(bundle.output.kind);
  out += "\n";
  out += "output_sha256=";
  out += bundle.output.sha256;
  out += "\n";
  out += "output_size=";
  out += std::to_string(bundle.output.size);
  out += "\n";
  const std::vector<CheckKind> checks = mandatory_checks(bundle.transformation);
  out += "required_check_count=";
  out += std::to_string(checks.size());
  out += "\n";
  for (CheckKind check : checks) {
    out += "required_check=";
    out += check_kind_name(check);
    out += "\n";
  }
  std::vector<std::string> deps = bundle.dependencies;
  std::sort(deps.begin(), deps.end());
  deps.erase(std::unique(deps.begin(), deps.end()), deps.end());
  out += "dependency_count=";
  out += std::to_string(deps.size());
  out += "\n";
  for (const std::string& dep : deps) {
    out += "dependency=";
    out += dep;
    out += "\n";
  }
  return out;
}

std::string serialize_bundle(const TVBundle& bundle) {
  std::string body = serialize_bundle_body(bundle);
  const std::string integrity = proof::sha256_hex(body);
  std::string out = std::move(body);
  out += "integrity_sha256=";
  out += integrity;
  out += "\n";
  return out;
}

Status deserialize_bundle(std::string_view input, TVBundle& out,
                          const TVLimits& limits, std::string& error) {
  error.clear();
  TVBundle bundle;
  if (input.size() > limits.max_bundle_bytes) {
    error = "bundle exceeds max_bundle_bytes";
    return Status::ResourceLimit;
  }
  if (input.empty() || input.back() != '\n') {
    error = "bundle must end with LF";
    return Status::InvalidCertificate;
  }
  for (char ch : input) {
    if (ch == '\r' || ch == '\0') {
      error = "bundle contains CR or NUL";
      return Status::InvalidCertificate;
    }
  }
  // Footer is the last non-empty line and must start with integrity_sha256=.
  const std::size_t footer_start = input.rfind("\n", input.size() - 2);
  if (footer_start == std::string_view::npos) {
    error = "bundle missing body";
    return Status::InvalidCertificate;
  }
  const std::string_view footer_line =
      input.substr(footer_start + 1, input.size() - footer_start - 2);
  constexpr std::string_view kFooterPrefix = "integrity_sha256=";
  if (footer_line.size() != kFooterPrefix.size() + 64 ||
      footer_line.substr(0, kFooterPrefix.size()) != kFooterPrefix ||
      !is_sha256_hex(footer_line.substr(kFooterPrefix.size()))) {
    error = "missing or malformed integrity footer";
    return Status::InvalidCertificate;
  }
  const std::string_view body = input.substr(0, footer_start + 1);
  const std::string actual = proof::sha256_hex(body);
  if (!proof::constant_time_equal(
          actual, std::string(footer_line.substr(kFooterPrefix.size())))) {
    error = "integrity footer mismatch";
    return Status::InvalidCertificate;
  }
  bundle.integrity_sha256.assign(
      footer_line.substr(kFooterPrefix.size()).begin(),
      footer_line.substr(kFooterPrefix.size()).end());

  std::size_t cursor = 0;
  std::string_view line;
  auto require_line = [&](std::string_view expected, std::string& err) -> bool {
    if (!split_next_line(body, cursor, line)) {
      err = "unexpected end of bundle";
      return false;
    }
    if (line != expected) {
      err = "unexpected line where '" + std::string(expected) + "' was required";
      return false;
    }
    return true;
  };
  auto field = [&](std::string_view key, std::string_view& value,
                   std::string& err) -> bool {
    if (!split_next_line(body, cursor, line)) {
      err = "missing field " + std::string(key);
      return false;
    }
    if (line.size() <= key.size() + 1 || line.substr(0, key.size()) != key ||
        line[key.size()] != '=') {
      err = "expected field " + std::string(key);
      return false;
    }
    value = line.substr(key.size() + 1);
    return true;
  };
  if (!require_line(kBundleFormatVersion, error)) return Status::InvalidCertificate;

  std::string_view value;
  if (!field("transformation", value, error)) return Status::InvalidCertificate;
  if (!parse_transformation(value, bundle.transformation)) {
    error = "unknown transformation";
    return Status::InvalidCertificate;
  }
  if (!field("transform_version", value, error)) return Status::InvalidCertificate;
  std::uint64_t version = 0;
  if (!parse_u64(value, version) || version != static_cast<std::uint64_t>(kTransformVersion)) {
    error = "unsupported transform_version";
    return Status::InvalidCertificate;
  }
  bundle.transform_version = kTransformVersion;

  if (!field("spec_id", value, error) ||
      !percent_decode_canonical(value, bundle.spec_id, error)) {
    if (error.empty()) error = "missing spec_id";
    return Status::InvalidCertificate;
  }
  if (bundle.spec_id.empty() || bundle.spec_id.size() > 512) {
    error = "spec_id must be nonempty and at most 512 bytes";
    return Status::InvalidCertificate;
  }
  if (!field("spec_sha256", value, error) || !parse_hex_sha(value, bundle.spec_sha256)) {
    error = "invalid spec_sha256";
    return Status::InvalidCertificate;
  }
  if (!field("producer_kind", value, error) ||
      !percent_decode_canonical(value, bundle.producer_kind, error)) {
    error = error.empty() ? "missing producer_kind" : error;
    return Status::InvalidCertificate;
  }
  if (bundle.producer_kind.empty() || bundle.producer_kind.size() > 128) {
    error = "producer_kind must be nonempty and at most 128 bytes";
    return Status::InvalidCertificate;
  }

  auto parse_descriptor = [&](const char* kind_key, const char* sha_key,
                              const char* size_key, ArtifactDescriptor& desc,
                              std::string& err) -> bool {
    std::string_view k, s, z;
    if (!field(kind_key, k, err) || !parse_artifact_kind(k, desc.kind)) {
      if (err.empty()) err = std::string("invalid ") + kind_key;
      return false;
    }
    if (!field(sha_key, s, err) || !parse_hex_sha(s, desc.sha256)) {
      if (err.empty()) err = std::string("invalid ") + sha_key;
      return false;
    }
    std::uint64_t size = 0;
    if (!field(size_key, z, err) || !parse_u64(z, size)) {
      if (err.empty()) err = std::string("invalid ") + size_key;
      return false;
    }
    desc.size = size;
    return true;
  };
  if (!parse_descriptor("input_kind", "input_sha256", "input_size", bundle.input, error) ||
      !parse_descriptor("output_kind", "output_sha256", "output_size", bundle.output, error))
    return Status::InvalidCertificate;

  if (!field("required_check_count", value, error)) return Status::InvalidCertificate;
  std::uint64_t check_count = 0;
  if (!parse_u64(value, check_count) || check_count > 32) {
    error = "invalid required_check_count";
    return Status::InvalidCertificate;
  }
  std::vector<CheckKind> declared_checks;
  for (std::uint64_t i = 0; i < check_count; ++i) {
    std::string_view name;
    if (!field("required_check", name, error)) return Status::InvalidCertificate;
    CheckKind check;
    if (!parse_check_kind(name, check)) {
      error = "unknown required check";
      return Status::InvalidCertificate;
    }
    declared_checks.push_back(check);
  }
  const std::vector<CheckKind> expected_checks = mandatory_checks(bundle.transformation);
  if (declared_checks != expected_checks) {
    error = "required checks must exactly match the fixed mandatory list";
    return Status::InvalidCertificate;
  }
  bundle.required_checks = declared_checks;

  if (!field("dependency_count", value, error)) return Status::InvalidCertificate;
  std::uint64_t dep_count = 0;
  if (!parse_u64(value, dep_count) || dep_count > limits.max_dependencies) {
    error = "dependency_count exceeds limit";
    return Status::ResourceLimit;
  }
  std::string previous;
  for (std::uint64_t i = 0; i < dep_count; ++i) {
    std::string_view dep;
    std::string dep_sha;
    if (!field("dependency", dep, error) || !parse_hex_sha(dep, dep_sha)) {
      error = "invalid dependency digest";
      return Status::InvalidCertificate;
    }
    if (!previous.empty() && dep_sha <= previous) {
      error = "dependencies must be unique and sorted ascending";
      return Status::InvalidCertificate;
    }
    previous = dep_sha;
    bundle.dependencies.push_back(dep_sha);
  }
  if (cursor != body.size()) {
    error = "trailing data in bundle body";
    return Status::InvalidCertificate;
  }
  // Semantic transformation/artifact-kind consistency is checked here so a
  // mismatched descriptor pair is rejected as invalid evidence.
  if (bundle.input.kind != transformation_input_kind(bundle.transformation) ||
      bundle.output.kind != transformation_output_kind(bundle.transformation)) {
    error = "artifact kinds do not match the declared transformation";
    return Status::InvalidCertificate;
  }
  out = std::move(bundle);
  return Status::Proven;
}

}  // namespace nirq::nve::tv
