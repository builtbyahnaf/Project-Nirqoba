// S6 canonical metadata and digest unit tests (1.262-beta).
#include "test_harness.h"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#include "nirqoba/NVE/ProofCrypto.h"
#include "nirqoba/SupplyChain/Canonical.h"
#include "nirqoba/SupplyChain/Digest.h"

using namespace nirq::supplychain;

namespace {

std::filesystem::path unique_sc_dir(const char* tag) {
  static std::atomic<int> counter{0};
  const auto dir = std::filesystem::temp_directory_path() /
                   (std::string("nrq_s6_") + tag + "_" +
                    std::to_string(counter.fetch_add(1)) + "_" +
                    std::to_string(std::rand()));
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  std::filesystem::create_directories(dir, ec);
  return dir;
}

}  // namespace

TEST(SupplyChainCanonical, WriteParseRoundTripAndFooterTamperRejected) {
  CanonicalWriter writer("TEST-FORMAT-V1");
  ASSERT_TRUE(writer.add("name", "alpha beta"));
  ASSERT_TRUE(writer.add_encoded("pair", join_components({"a|b", "value"})));
  ASSERT_TRUE(writer.ok());
  const std::string text = writer.finish();
  ASSERT_TRUE(text.rfind("TEST-FORMAT-V1\n", 0) == 0);

  CanonicalObject object;
  std::string error;
  ASSERT_TRUE(object.parse(text, "TEST-FORMAT-V1", {"name", "pair"}, error));
  std::string name;
  ASSERT_TRUE(object.required("name", name, error));
  ASSERT_EQ(name, std::string("alpha beta"));
  std::string encoded;
  ASSERT_TRUE(object.required_encoded("pair", encoded, error));
  std::vector<std::string> parts;
  ASSERT_TRUE(split_components(encoded, parts, error));
  ASSERT_EQ(parts.size(), std::size_t{2});
  ASSERT_EQ(parts[0], std::string("a|b"));

  std::string tampered = text;
  tampered[tampered.find("alpha")] = 'A';
  CanonicalObject bad;
  ASSERT_FALSE(bad.parse(tampered, "TEST-FORMAT-V1", {"name", "pair"}, error));
  ASSERT_FALSE(bad.parse(tampered + "extra=1\n", "TEST-FORMAT-V1",
                         {"name", "pair", "extra"}, error));
}

TEST(SupplyChainCanonical, RejectsCrLfUnknownDuplicateAndNonCanonical) {
  CanonicalObject object;
  std::string error;
  ASSERT_FALSE(object.parse("TEST-FORMAT-V1\r\nname=a\n", "TEST-FORMAT-V1",
                            {"name"}, error));
  ASSERT_FALSE(object.parse("TEST-FORMAT-V1\nname=a", "TEST-FORMAT-V1",
                            {"name"}, error));

  CanonicalWriter writer("TEST-FORMAT-V1");
  ASSERT_TRUE(writer.add("name", "a"));
  const std::string valid = writer.finish();
  // Unknown keys are rejected by the allowlist.
  ASSERT_FALSE(object.parse(valid, "TEST-FORMAT-V1", {"other"}, error));
  // Duplicate scalar fields are rejected on access.
  const std::string body = "TEST-FORMAT-V1\nname=a\nname=b\n";
  const std::string duplicate =
      body + "integrity_sha256=" +
      nirq::nve::proof::sha256_hex(body) + "\n";
  ASSERT_TRUE(object.parse(duplicate, "TEST-FORMAT-V1", {"name"}, error));
  std::string value;
  ASSERT_FALSE(object.required("name", value, error));
  // Non-canonical percent-encoding (lowercase hex escape) is rejected.
  const std::string bad_body = "TEST-FORMAT-V1\nname=%61\n";
  const std::string bad_encoding =
      bad_body + "integrity_sha256=" +
      nirq::nve::proof::sha256_hex(bad_body) + "\n";
  ASSERT_FALSE(object.parse(bad_encoding, "TEST-FORMAT-V1", {"name"}, error));
}

TEST(SupplyChainCanonical, PercentEncodingCompositeAndBounds) {
  const std::string raw = "caf\xc3\xa9|100%\n";
  const std::string encoded = percent_encode(raw);
  ASSERT_TRUE(encoded.find('|') == std::string::npos);
  std::string decoded;
  ASSERT_TRUE(percent_decode(encoded, decoded));
  ASSERT_EQ(decoded, raw);
  std::vector<std::string> parts;
  std::string error;
  const std::string joined = join_components({"../x", "a|b", ""});
  ASSERT_TRUE(split_components(joined, parts, error));
  ASSERT_EQ(parts.size(), std::size_t{3});
  ASSERT_EQ(parts[0], std::string("../x"));
  ASSERT_EQ(parts[1], std::string("a|b"));
  ASSERT_EQ(parts[2], std::string(""));

  std::uint64_t number = 0;
  ASSERT_TRUE(parse_uint64_decimal("18446744073709551615", number));
  ASSERT_FALSE(parse_uint64_decimal("18446744073709551616", number));
  ASSERT_FALSE(parse_uint64_decimal("-1", number));
  ASSERT_TRUE(is_sha256_hex(std::string(64, 'a')));
  ASSERT_FALSE(is_sha256_hex(std::string(64, 'A')));
  ASSERT_FALSE(is_sha256_hex(std::string(63, 'a')));
}

TEST(SupplyChainCanonical, WriterEnforcesSameBoundsAsParser) {
  // A value that fits alone but pushes the complete line past the line limit
  // is rejected, matching the parser's per-line bound.
  CanonicalWriter overlong("TEST-FORMAT-V1");
  ASSERT_FALSE(overlong.add("name", std::string(kMaxCanonicalLineBytes, 'a')));
  ASSERT_FALSE(overlong.ok());

  // A line exactly at the limit is accepted and round-trips through the parser.
  CanonicalWriter exact("TEST-FORMAT-V1");
  const std::size_t exact_value_len =
      kMaxCanonicalLineBytes - std::string("name=").size();
  ASSERT_TRUE(exact.add("name", std::string(exact_value_len, 'a')));
  CanonicalObject object;
  std::string error;
  ASSERT_TRUE(object.parse(exact.finish(), "TEST-FORMAT-V1", {"name"}, error));
  std::string name;
  ASSERT_TRUE(object.required("name", name, error));
  ASSERT_EQ(name.size(), exact_value_len);

  // Fill a document to the exact byte limit including header, newlines and
  // integrity footer. The output must be accepted by parse(), and a further
  // line must be rejected because it cannot fit with the footer.
  const std::string header = "TEST-FORMAT-V1";
  const std::size_t header_len = header.size() + 1u;
  const std::size_t footer_len = 17u + 64u + 1u;
  const std::string key = "item";
  const std::string full(kMaxCanonicalLineBytes - key.size() - 1u, 'a');
  const std::size_t per_line = kMaxCanonicalLineBytes + 1u;
  const std::size_t capacity = kMaxCanonicalBytes - header_len - footer_len;
  const std::size_t full_lines = capacity / per_line;
  const std::size_t remainder = capacity % per_line;
  CanonicalWriter filled(header);
  for (std::size_t i = 0; i < full_lines; ++i) {
    ASSERT_TRUE(filled.add(key, full));
  }
  const std::size_t partial_line_bytes = remainder - 1u;
  ASSERT_TRUE(partial_line_bytes > key.size() + 1u);
  const std::size_t partial_value_len = partial_line_bytes - key.size() - 1u;
  ASSERT_TRUE(partial_value_len <= kMaxCanonicalLineBytes);
  ASSERT_TRUE(
      filled.add(key, std::string(partial_value_len, 'b')));
  const std::string max_text = filled.finish();
  ASSERT_EQ(max_text.size(), kMaxCanonicalBytes);
  CanonicalObject max_object;
  ASSERT_TRUE(
      max_object.parse(max_text, header, {"item"}, error));
  ASSERT_FALSE(filled.add(key, "x"));
  ASSERT_FALSE(filled.ok());
}

TEST(SupplyChainCanonical, S13DocumentMutationAndPercentDecodeRejection) {
  CanonicalWriter writer("TEST-FORMAT-V1");
  ASSERT_TRUE(writer.add("name", "alpha beta"));
  ASSERT_TRUE(writer.add("count", "42"));
  ASSERT_TRUE(writer.ok());
  const std::string text = writer.finish();
  CanonicalObject object;
  std::string error;
  ASSERT_TRUE(object.parse(text, "TEST-FORMAT-V1", {"name", "count"}, error));
  for (std::size_t pos = 0; pos < text.size(); pos += 2) {
    std::string mutated = text;
    mutated[pos] = static_cast<char>(
        static_cast<unsigned char>(mutated[pos]) ^ 0x01u);
    CanonicalObject candidate;
    ASSERT_FALSE(candidate.parse(mutated, "TEST-FORMAT-V1",
                                 {"name", "count"}, error));
  }
  for (std::size_t len = 0; len < text.size(); len += 2) {
    CanonicalObject candidate;
    ASSERT_FALSE(candidate.parse(text.substr(0, len), "TEST-FORMAT-V1",
                                 {"name", "count"}, error));
  }
  std::string decoded;
  ASSERT_FALSE(percent_decode("%", decoded));
  ASSERT_FALSE(percent_decode("%2", decoded));
  ASSERT_FALSE(percent_decode("%GG", decoded));
  ASSERT_FALSE(percent_decode("abc%", decoded));
  std::vector<std::string> parts;
  ASSERT_FALSE(split_components("", parts, error));
  ASSERT_FALSE(split_components("bad%", parts, error));
  ASSERT_FALSE(split_components("bad%ZZ", parts, error));
}

TEST(SupplyChainDigest, StreamingSha256MatchesKnownVectorAndOneShot) {
  const std::string vector = "abc";
  ASSERT_EQ(nirq::nve::proof::sha256_hex(vector),
            std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
  nirq::nve::proof::Sha256 hasher;
  hasher.update("a", 1);
  hasher.update("b", 1);
  hasher.update("c", 1);
  ASSERT_EQ(hasher.hex_digest(),
            std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
  ASSERT_EQ(hasher.hex_digest(), std::string(""));

  std::string big(100000, 'x');
  FileDigest one_shot;
  ASSERT_TRUE(digest_bytes(big, one_shot));
  nirq::nve::proof::Sha256 streamed;
  for (std::size_t offset = 0; offset < big.size(); offset += 777) {
    const std::size_t len = std::min<std::size_t>(777, big.size() - offset);
    streamed.update(big.data() + offset, len);
  }
  ASSERT_EQ(streamed.hex_digest(), one_shot.sha256);
  ASSERT_EQ(one_shot.size_bytes, static_cast<std::uint64_t>(big.size()));
}

TEST(SupplyChainDigest, FileDigestAtomicWriteAndBoundedRead) {
  const auto dir = unique_sc_dir("digest");
  const auto file = dir / "artifact.bin";
  std::string error;
  ASSERT_TRUE(write_file_atomic(file, "hello artifact", error));
  FileDigest digest;
  ASSERT_TRUE(digest_file(file, digest, error));
  ASSERT_EQ(digest.size_bytes, std::uint64_t{14});
  ASSERT_EQ(digest.sha256, nirq::nve::proof::sha256_hex("hello artifact"));
  std::string content;
  ASSERT_TRUE(read_bounded_file(file, 14, content, error));
  ASSERT_EQ(content, std::string("hello artifact"));
  ASSERT_FALSE(read_bounded_file(file, 13, content, error));
  ASSERT_TRUE(write_file_atomic(file, "replacement", error));
  ASSERT_TRUE(read_bounded_file(file, 100, content, error));
  ASSERT_EQ(content, std::string("replacement"));
  ASSERT_FALSE(digest_file(dir / "missing.bin", digest, error));

  // Exclusive creation must fail on an existing path without modifying it.
  const auto exclusive = dir / "exclusive.bin";
  ASSERT_TRUE(write_file_exclusive(exclusive, "first", error));
  ASSERT_FALSE(write_file_exclusive(exclusive, "second", error));
  ASSERT_TRUE(read_bounded_file(exclusive, 100, content, error));
  ASSERT_EQ(content, std::string("first"));

  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}
