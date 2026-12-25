#include "test_harness.h"

#include <cstdint>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "nirqoba/runtime/unicode.h"

using namespace std;

namespace {

string encode_utf8(uint32_t cp) {
  string out;
  if (cp <= 0x7F) {
    out.push_back(static_cast<char>(cp));
  } else if (cp <= 0x7FF) {
    out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp <= 0xFFFF) {
    out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
  return out;
}

}  // namespace

TEST(UnicodeTest, Utf8ValidationAndStrictDecoding) {
  const string valid = "A\xC3\xA9\xE4\xB8\xAD\xF0\x9F\x98\x80";
  ASSERT_EQ(nrq_unicode_utf8_validate(valid.data(),
                                      static_cast<int64_t>(valid.size())),
            int32_t{1});
  ASSERT_TRUE(nrq_unicode_utf8_count_codepoints(
                  valid.data(), static_cast<int64_t>(valid.size())) == 4);
  ASSERT_EQ(nrq_unicode_utf8_validate("", 0), int32_t{1});
  ASSERT_EQ(nrq_unicode_utf8_count_codepoints("", 0), int64_t{0});

  struct Case {
    string bytes;
    int32_t error;
  };
  const vector<Case> invalid = {
      {"\x80", -1},              // stray continuation
      {"\xC0\xAF", -1},          // overlong
      {"\xE0\x80\xAF", -1},      // overlong
      {"\xED\xA0\x80", -1},      // surrogate
      {"\xF4\x90\x80\x80", -1},  // above U+10FFFF
      {"\xF5\x80\x80\x80", -1},  // invalid lead
      {"\xC3", -2},              // truncated
      {"\xE4\xB8", -2},          // truncated
      {"\xF0\x9F\x98", -2},      // truncated
  };
  for (const Case& c : invalid) {
    ASSERT_EQ(nrq_unicode_utf8_validate(c.bytes.data(),
                                        static_cast<int64_t>(c.bytes.size())),
              int32_t{0});
    int32_t cp = 0;
    ASSERT_EQ(nrq_unicode_utf8_next(c.bytes.data(),
                                    static_cast<int64_t>(c.bytes.size()), 0, &cp),
              c.error);
    ASSERT_TRUE(nrq_unicode_utf8_count_codepoints(
                    c.bytes.data(), static_cast<int64_t>(c.bytes.size())) == -1);
  }

  const vector<uint32_t> scalars = {0, 0x7F, 0x80, 0x7FF, 0x800, 0xD7FF,
                                    0xE000, 0xFFFF, 0x10000, 0x1F600, 0x10FFFF};
  for (uint32_t cp : scalars) {
    char buffer[4] = {};
    const int32_t n = nrq_unicode_utf8_encode(cp, buffer, 4);
    ASSERT_TRUE(n >= 1 && n <= 4);
    const string encoded = encode_utf8(cp);
    ASSERT_EQ(n, static_cast<int32_t>(encoded.size()));
    ASSERT_TRUE(string(buffer, static_cast<size_t>(n)) == encoded);
    int32_t decoded = -1;
    ASSERT_EQ(nrq_unicode_utf8_next(encoded.data(),
                                    static_cast<int64_t>(encoded.size()), 0,
                                    &decoded),
              n);
    ASSERT_EQ(decoded, static_cast<int32_t>(cp));
  }
  char small[2] = {};
  ASSERT_EQ(nrq_unicode_utf8_encode(0x4E2D, small, 2), int32_t{-2});
  ASSERT_EQ(nrq_unicode_utf8_encode(0xD800, small, 2), int32_t{-1});
  ASSERT_EQ(nrq_unicode_utf8_encode(0x110000, small, 2), int32_t{-1});
}

TEST(UnicodeTest, Utf16SurrogatePairsAndRoundTrips) {
  uint16_t units[8] = {};
  ASSERT_EQ(nrq_unicode_utf16_encode(0x1F600, units, 8), int32_t{2});
  ASSERT_EQ(units[0], uint16_t{0xD83D});
  ASSERT_EQ(units[1], uint16_t{0xDE00});
  ASSERT_EQ(nrq_unicode_utf16_encode(0x4E2D, units + 2, 6), int32_t{1});
  ASSERT_EQ(units[2], uint16_t{0x4E2D});
  ASSERT_EQ(nrq_unicode_utf16_encode(0xD800, units, 8), int32_t{-1});
  ASSERT_EQ(nrq_unicode_utf16_encode(0x1F600, units, 1), int32_t{-2});

  int32_t cp = 0;
  ASSERT_EQ(nrq_unicode_utf16_decode(units, 3, 0, &cp), int32_t{2});
  ASSERT_EQ(cp, int32_t{0x1F600});
  ASSERT_EQ(nrq_unicode_utf16_decode(units, 3, 2, &cp), int32_t{1});
  ASSERT_EQ(cp, int32_t{0x4E2D});
  ASSERT_EQ(nrq_unicode_utf16_decode(units, 3, 3, &cp), int32_t{0});

  const uint16_t lone_low[1] = {0xDE00};
  ASSERT_EQ(nrq_unicode_utf16_decode(lone_low, 1, 0, &cp), int32_t{-1});
  const uint16_t lone_high[1] = {0xD83D};
  ASSERT_EQ(nrq_unicode_utf16_decode(lone_high, 1, 0, &cp), int32_t{-2});
  const uint16_t bad_pair[2] = {0xD83D, 0x4E2D};
  ASSERT_EQ(nrq_unicode_utf16_decode(bad_pair, 2, 0, &cp), int32_t{-1});

  const string text = "A\xC3\xA9\xE4\xB8\xAD\xF0\x9F\x98\x80";
  ASSERT_EQ(nrq_unicode_utf16_length(text.data(),
                                     static_cast<int64_t>(text.size())),
            int64_t{5});
  uint16_t converted[8] = {};
  const int32_t encoded =
      nrq_unicode_utf8_to_utf16(text.data(), static_cast<int64_t>(text.size()),
                                converted, 8);
  ASSERT_EQ(encoded, int32_t{5});
  char back[32] = {};
  const int32_t decoded = nrq_unicode_utf16_to_utf8(
      converted, encoded, back, static_cast<int32_t>(sizeof(back)));
  ASSERT_EQ(decoded, static_cast<int32_t>(text.size()));
  ASSERT_TRUE(string(back, static_cast<size_t>(decoded)) == text);

  ASSERT_EQ(nrq_unicode_utf8_to_utf16(text.data(),
                                      static_cast<int64_t>(text.size()),
                                      converted, 4),
            int32_t{-2});
  const uint16_t malformed[2] = {0xD800, 0x0041};
  ASSERT_EQ(nrq_unicode_utf16_to_utf8(malformed, 2, back,
                                      static_cast<int32_t>(sizeof(back))),
            int32_t{-1});
}

TEST(UnicodeTest, GraphemeSegmentationExamples) {
  struct Case {
    string text;
    int64_t clusters;
    int64_t width;
  };
  const vector<Case> cases = {
      {"", 0, 0},
      {"abc", 3, 3},
      {"e\xCC\x81", 1, 1},                          // e + combining acute
      {"\xE4\xB8\xAD\xE6\x96\x87", 2, 4},           // CJK wide
      {"\xF0\x9F\x98\x80", 1, 2},                   // grinning emoji
      {"\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9\xE2\x80\x8D"
       "\xF0\x9F\x91\xA7",
       1, 2},                                       // ZWJ family
      {"\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD", 1, 2},   // emoji + modifier
      {"\xF0\x9F\x87\xBA\xF0\x9F\x87\xB8", 1, 2},   // regional pair US
      {"\xC2\xA9\xEF\xB8\x8F", 1, 2},               // copyright + VS16
      {"a\r\nb", 3, 2},                             // CRLF one cluster
  };
  for (const Case& c : cases) {
    const char* data = c.text.empty() ? "" : c.text.data();
    const int64_t len = static_cast<int64_t>(c.text.size());
    ASSERT_EQ(nrq_unicode_utf8_validate(data, len), int32_t{1});
    ASSERT_EQ(nrq_unicode_grapheme_count(data, len), c.clusters);
    ASSERT_EQ(nrq_unicode_display_width(data, len), c.width);
    int64_t offset = 0;
    int64_t seen = 0;
    while (offset < len) {
      const int64_t next = nrq_unicode_grapheme_next(data, len, offset);
      ASSERT_TRUE(next > offset && next <= len);
      ASSERT_TRUE(nrq_unicode_grapheme_width(data, len, offset) >= 0);
      offset = next;
      ++seen;
    }
    ASSERT_EQ(seen, c.clusters);
  }
  ASSERT_EQ(nrq_unicode_codepoint_width(0x65), int32_t{1});
  ASSERT_EQ(nrq_unicode_codepoint_width(0x0301), int32_t{0});
  ASSERT_EQ(nrq_unicode_codepoint_width(0x4E2D), int32_t{2});
  ASSERT_EQ(nrq_unicode_codepoint_width(0x1F600), int32_t{2});
  ASSERT_EQ(nrq_unicode_codepoint_width(0x0A), int32_t{0});
  ASSERT_EQ(nrq_unicode_codepoint_width(0xD800), int32_t{-1});
}

TEST(UnicodeTest, OfficialGraphemeBreakTest15_1) {
  const string path = string(NIRQOBA_TEST_SOURCE_DIR) +
                      "/tests/unicode/GraphemeBreakTest-15.1.0.txt";
  ifstream in(path);
  ASSERT_TRUE(in.good());
  string line;
  int cases = 0;
  while (getline(in, line)) {
    // The symbol bytes are UTF-8 for U+00F7 (divide) and U+00D7 (times).
    if (line.find("\xC3\xB7") == string::npos &&
        line.find("\xC3\x97") == string::npos) {
      continue;
    }
    if (line.rfind("#", 0) == 0) continue;
    istringstream tokens(line.substr(0, line.find('#')));
    vector<uint32_t> cps;
    vector<bool> break_before;
    vector<string> raw;
    string token;
    while (tokens >> token) raw.push_back(token);
    uint32_t current = 0;
    bool have_cp = false;
    bool pending_break = false;
    for (const string& t : raw) {
      if (t == "\xC3\xB7") {
        pending_break = true;
      } else if (t == "\xC3\x97") {
        pending_break = false;
      } else {
        current = static_cast<uint32_t>(stoul(t, nullptr, 16));
        if (have_cp) {
          break_before.push_back(pending_break);
        } else {
          break_before.push_back(false);
        }
        cps.push_back(current);
        have_cp = true;
      }
    }
    // break_before[i] is meaningful for i >= 1: true means a break before cp i.
    string bytes;
    vector<int64_t> expected;
    for (size_t i = 0; i < cps.size(); ++i) {
      if (i > 0 && break_before[i]) {
        expected.push_back(static_cast<int64_t>(bytes.size()));
      }
      bytes += encode_utf8(cps[i]);
    }
    expected.insert(expected.begin(), 0);
    expected.push_back(static_cast<int64_t>(bytes.size()));

    const char* data = bytes.data();
    const int64_t len = static_cast<int64_t>(bytes.size());
    const int64_t count = nrq_unicode_grapheme_count(data, len);
    ASSERT_EQ(count, static_cast<int64_t>(expected.size()) - 1);
    for (int64_t i = 0; i <= count; ++i) {
      ASSERT_EQ(nrq_unicode_grapheme_boundary(data, len, i), expected[i]);
    }
    int64_t offset = 0;
    int64_t index = 0;
    while (offset < len) {
      const int64_t next = nrq_unicode_grapheme_next(data, len, offset);
      ASSERT_EQ(next, expected[static_cast<size_t>(++index)]);
      offset = next;
    }
    ++cases;
  }
  // Unicode 15.1 official GraphemeBreakTest contains 1187 test lines.
  ASSERT_EQ(cases, 1187);
}
