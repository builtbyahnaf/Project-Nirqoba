#include "test_harness.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include "win32_errors_linux.h"
#include <sys/stat.h>
#endif

#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "nirqoba/runtime/fs_ops.h"
#include "nirqoba/runtime/glob.h"

using namespace std;

namespace {

class CwdGuard {
 public:
  CwdGuard() {
    std::error_code ec;
    original_ = std::filesystem::current_path(ec);
    valid_ = !ec;
  }
  ~CwdGuard() {
    if (!valid_) return;
    std::error_code ec;
    std::filesystem::current_path(original_, ec);
  }
  CwdGuard(const CwdGuard&) = delete;
  CwdGuard& operator=(const CwdGuard&) = delete;

 private:
  std::filesystem::path original_;
  bool valid_ = false;
};

struct GlobOutcome {
  int32_t status = 0;
  vector<string> entries;
};

GlobOutcome run_request(const vector<string>& patterns,
                        const vector<string>& excludes,
                        bool include_hidden = false) {
  GlobOutcome outcome;
  void* request = nrq_glob_request_create(include_hidden ? 1 : 0);
  if (request == nullptr) {
    outcome.status = 8;
    return outcome;
  }
  for (const string& pattern : patterns) {
    const int32_t status =
        nrq_glob_request_add_pattern(request, pattern.c_str());
    if (status != 0) {
      outcome.status = status;
      nrq_glob_request_free(request);
      return outcome;
    }
  }
  for (const string& exclude : excludes) {
    const int32_t status =
        nrq_glob_request_add_exclude(request, exclude.c_str());
    if (status != 0) {
      outcome.status = status;
      nrq_glob_request_free(request);
      return outcome;
    }
  }
  const int32_t run_status = nrq_glob_request_run(request);
  if (run_status != 0) {
    outcome.status = run_status;
    nrq_glob_request_free(request);
    return outcome;
  }
  const int64_t count = nrq_glob_request_count(request);
  for (int64_t i = 0; i < count; ++i) {
    outcome.entries.push_back(nrq_glob_request_entry(request, i));
  }
  nrq_glob_request_free(request);
  return outcome;
}

string join_entries(const vector<string>& entries) {
  string out;
  for (size_t i = 0; i < entries.size(); ++i) {
    if (i != 0) out += " | ";
    out += entries[i];
  }
  return out;
}

void expect_entries(const GlobOutcome& outcome, const vector<string>& expected) {
  ASSERT_EQ(outcome.status, int32_t{0});
  ASSERT_EQ(join_entries(outcome.entries), join_entries(expected));
}

string generic_path(const std::filesystem::path& path) {
  string text = path.string();
  for (char& ch : text) {
    if (ch == '\\') ch = '/';
  }
  return text;
}

void make_tree(const std::filesystem::path& root) {
  const vector<string> files = {
      "main.nrqba",
      "core.cpp",
      "notes.txt",
      ".hidden.txt",
      "hidden_attr.txt",
      "src/app.nrqba",
      "src/util.cpp",
      "src/sub/nested.nrqba",
      "src/sub/deep/leaf.nrqba",
      "assets/logo.png",
      "assets/font.ttf",
      "assets/icons/arrow.png",
      "docs/readme.txt",
      "docs/guide/intro.txt",
      "unicode/\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E.nrqba",
      "unicode/caf\xC3\xA9.txt",
      ".hiddendir/secret.txt",
  };
  const string base = generic_path(root);
  nrq_fs_create_dir_all(base.c_str());
  for (const string& file : files) {
    const string full = base + "/" + file;
    const size_t slash = full.find_last_of('/');
    const string parent = full.substr(0, slash);
    nrq_fs_create_dir_all(parent.c_str());
    nrq_fs_write_bytes(full.c_str(), "x", 1);
  }
#if defined(_WIN32)
  const std::filesystem::path hidden = root / "hidden_attr.txt";
  SetFileAttributesW(hidden.wstring().c_str(),
                     FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_NORMAL);
#endif
}

}  // namespace

TEST(GlobMatchTest, WildcardsRespectComponentAndUnicodeBoundaries) {
  ASSERT_EQ(nrq_glob_match("*.nrqba", "main.nrqba"), int32_t{1});
  ASSERT_EQ(nrq_glob_match("*.nrqba", "src/main.nrqba"), int32_t{0});
  ASSERT_EQ(nrq_glob_match("*.NRQBA", "main.nrqba"), int32_t{1});
  ASSERT_EQ(nrq_glob_match("SRC/*.nrqba", "src/app.nrqba"), int32_t{1});
  // Both `/` and `\` are accepted lexically as component separators.
  ASSERT_EQ(nrq_glob_match("src/*.nrqba", "src\\app.nrqba"), int32_t{1});
  ASSERT_EQ(nrq_glob_match("assets/*", "assets/logo.png"), int32_t{1});
  ASSERT_EQ(nrq_glob_match("assets/*", "assets/icons/arrow.png"), int32_t{0});
  ASSERT_EQ(nrq_glob_match("*.cpp", "core.cpp"), int32_t{1});
  ASSERT_EQ(nrq_glob_match("*.cpp", "core.nrqba"), int32_t{0});

  ASSERT_EQ(nrq_glob_match("a?.txt", "ab.txt"), int32_t{1});
  ASSERT_EQ(nrq_glob_match("a?.txt", "a.txt"), int32_t{0});
  ASSERT_EQ(nrq_glob_match("a?.txt", "a\xE6\x97\xA5.txt"), int32_t{1});
  ASSERT_EQ(nrq_glob_match("a?.txt", "a\xE6\x97\xA5\xE6\x9C\xAC.txt"),
            int32_t{0});
  ASSERT_EQ(nrq_glob_match("caf?.txt", "caf\xC3\xA9.txt"), int32_t{1});
  ASSERT_EQ(nrq_glob_match("*.\xE6\x97\xA5", "\xE6\x97\xA5.nrqba"),
            int32_t{0});
  ASSERT_EQ(nrq_glob_match("*.nrqba", "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E.nrqba"),
            int32_t{1});
  ASSERT_EQ(nrq_glob_match("", "anything"), int32_t{0});
  ASSERT_EQ(nrq_glob_match("bad", "anything"), int32_t{0});
  ASSERT_EQ(nrq_glob_match("*", nullptr), int32_t{0});
}

TEST(GlobMatchTest, RecursiveHiddenAndAbsoluteRules) {
  ASSERT_EQ(nrq_glob_match("src/**/*.nrqba", "src/a.nrqba"), int32_t{1});
  ASSERT_EQ(nrq_glob_match("src/**/*.nrqba", "src/sub/a.nrqba"), int32_t{1});
  ASSERT_EQ(nrq_glob_match("src/**/*.nrqba", "src/sub/deep/a.nrqba"),
            int32_t{1});
  ASSERT_EQ(nrq_glob_match("src/**/*.nrqba", "other/a.nrqba"), int32_t{0});
  ASSERT_EQ(nrq_glob_match("**/*.txt", "a.txt"), int32_t{1});
  ASSERT_EQ(nrq_glob_match("**/*.txt", "x/y/a.txt"), int32_t{1});
  ASSERT_EQ(nrq_glob_match("**/*.txt", "x/y/a.cpp"), int32_t{0});
  ASSERT_EQ(nrq_glob_match("src/**", "src/app.nrqba"), int32_t{1});
  ASSERT_EQ(nrq_glob_match("src/**", "src/sub/deep/x"), int32_t{1});
  ASSERT_EQ(nrq_glob_match("src/**", "other/x"), int32_t{0});

  ASSERT_EQ(nrq_glob_match("*.txt", ".hidden.txt"), int32_t{0});
  ASSERT_EQ(nrq_glob_match(".*", ".hidden.txt"), int32_t{1});
  ASSERT_EQ(nrq_glob_match("**/*.txt", ".dir/a.txt"), int32_t{0});
  ASSERT_EQ(nrq_glob_match("**/.dir/a.txt", ".dir/a.txt"), int32_t{1});
  ASSERT_EQ(nrq_glob_match("**/*.txt", "ok/a.txt"), int32_t{1});

#if defined(_WIN32)
  ASSERT_EQ(nrq_glob_match("C:/proj/*.nrqba", "c:\\proj\\main.nrqba"),
            int32_t{1});
  ASSERT_EQ(nrq_glob_match("C:/proj/*.nrqba", "D:/proj/main.nrqba"),
            int32_t{0});
  ASSERT_EQ(nrq_glob_match("//server/share/*.txt", "\\\\SERVER\\Share\\a.txt"),
            int32_t{1});
  ASSERT_EQ(nrq_glob_match("//server/share/*.txt", "//server/other/a.txt"),
            int32_t{0});
  ASSERT_EQ(nrq_glob_match("src/*.nrqba", "C:/proj/src/a.nrqba"),
            int32_t{0});
#else
  // POSIX paths have no drive letters or UNC shares.
  ASSERT_EQ(nrq_glob_match("/proj/*.nrqba", "/proj/main.nrqba"), int32_t{1});
  ASSERT_EQ(nrq_glob_match("/other/*.nrqba", "/proj/main.nrqba"), int32_t{0});
#endif
}

TEST(GlobRuntimeTest, TraversalCoversRequiredPatternsDeterministically) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / "nrq_glob_tree_patterns";
  std::error_code ec;
  fs::remove_all(root, ec);
  make_tree(root);

  CwdGuard guard;
  {
    std::error_code cwd_ec;
    std::filesystem::current_path(root, cwd_ec);
    ASSERT_FALSE(cwd_ec);
  }

  expect_entries(run_request({"*.nrqba"}, {}), {"main.nrqba"});
  expect_entries(run_request({"*.cpp"}, {}), {"core.cpp"});
  expect_entries(run_request({"src/*.nrqba"}, {}), {"src/app.nrqba"});
  expect_entries(run_request({"src/**/*.nrqba"}, {}),
                 {"src/app.nrqba", "src/sub/deep/leaf.nrqba",
                  "src/sub/nested.nrqba"});
  expect_entries(run_request({"assets/*"}, {}),
                 {"assets/font.ttf", "assets/icons", "assets/logo.png"});
#if defined(_WIN32)
  expect_entries(run_request({"**/*.txt"}, {}),
                 {"docs/guide/intro.txt", "docs/readme.txt", "notes.txt",
                  "unicode/caf\xC3\xA9.txt"});
#else
  // hidden_attr.txt only carries the Windows hidden attribute, so on POSIX it
  // is an ordinary visible file.
  expect_entries(run_request({"**/*.txt"}, {}),
                 {"docs/guide/intro.txt", "docs/readme.txt",
                  "hidden_attr.txt", "notes.txt",
                  "unicode/caf\xC3\xA9.txt"});
#endif
  expect_entries(run_request({"unicode/*.nrqba"}, {}),
                 {"unicode/\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E.nrqba"});
  expect_entries(run_request({"unicode/*"}, {}),
                 {"unicode/caf\xC3\xA9.txt",
                  "unicode/\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E.nrqba"});
  expect_entries(run_request({"*.nrqba"}, {}, true), {"main.nrqba"});

  const string absolute_pattern = generic_path(root) + "/src/*.nrqba";
  const string absolute_expected = generic_path(root) + "/src/app.nrqba";
  expect_entries(run_request({absolute_pattern}, {}), {absolute_expected});
}

TEST(GlobRuntimeTest, HiddenEntriesExclusionsAndDuplicateElimination) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / "nrq_glob_tree_filters";
  std::error_code ec;
  fs::remove_all(root, ec);
  make_tree(root);

  CwdGuard guard;
  {
    std::error_code cwd_ec;
    std::filesystem::current_path(root, cwd_ec);
    ASSERT_FALSE(cwd_ec);
  }

  expect_entries(run_request({".hidden.txt"}, {}), {".hidden.txt"});
  expect_entries(run_request({"hidden_attr.txt"}, {}), {"hidden_attr.txt"});
#if defined(_WIN32)
  expect_entries(run_request({"hidden_*.txt"}, {}), {});
#else
  // Only dotfiles are hidden on POSIX; the Windows hidden attribute does not
  // exist here.
  expect_entries(run_request({"hidden_*.txt"}, {}), {"hidden_attr.txt"});
#endif
  expect_entries(run_request({"hidden_*.txt"}, {}, true),
                 {"hidden_attr.txt"});
  expect_entries(run_request({".*"}, {}),
                 {".hidden.txt", ".hiddendir"});
  expect_entries(run_request({"**/*.txt"}, {}, true),
                 {".hidden.txt", ".hiddendir/secret.txt",
                  "docs/guide/intro.txt", "docs/readme.txt",
                  "hidden_attr.txt", "notes.txt",
                  "unicode/caf\xC3\xA9.txt"});

  expect_entries(run_request({"src/*.nrqba", "src/**/*.nrqba",
                              "**/*.nrqba"},
                             {}),
                 {"main.nrqba", "src/app.nrqba",
                  "src/sub/deep/leaf.nrqba", "src/sub/nested.nrqba",
                  "unicode/\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E.nrqba"});
  expect_entries(run_request({"src/**/*.nrqba"}, {"**/deep/*.nrqba"}),
                 {"src/app.nrqba", "src/sub/nested.nrqba"});
  expect_entries(run_request({"src/**/*.nrqba"}, {"src/sub/**"}),
                 {"src/app.nrqba"});

  const string absolute_pattern = generic_path(root) + "/**/*.nrqba";
  const string absolute_prefix = generic_path(root) + "/";
  expect_entries(run_request({absolute_pattern}, {"**/deep/*.nrqba"}),
                 {absolute_prefix + "main.nrqba",
                  absolute_prefix + "src/app.nrqba",
                  absolute_prefix + "src/sub/nested.nrqba",
                  absolute_prefix +
                      "unicode/\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E.nrqba"});
}

TEST(GlobRuntimeTest, InvalidPatternsAndMissingRootsReportPredictably) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / "nrq_glob_tree_errors";
  std::error_code ec;
  fs::remove_all(root, ec);
  fs::create_directories(root);

  CwdGuard guard;
  {
    std::error_code cwd_ec;
    std::filesystem::current_path(root, cwd_ec);
    ASSERT_FALSE(cwd_ec);
  }

  ASSERT_EQ(run_request({""}, {}).status, int32_t{87});
  ASSERT_EQ(run_request({"../outside/*.txt"}, {}).status, int32_t{87});
#if defined(_WIN32)
  ASSERT_EQ(run_request({"C:relative/*.txt"}, {}).status, int32_t{87});
  ASSERT_EQ(run_request({"//server"}, {}).status, int32_t{87});
#else
  ASSERT_EQ(run_request({"/"}, {}).status, int32_t{87});
#endif
  const GlobOutcome missing = run_request({"missing/**/*.txt"}, {});
  ASSERT_EQ(missing.status, int32_t{0});
  ASSERT_TRUE(missing.entries.empty());
  ASSERT_EQ(run_request({}, {}).status, int32_t{0});
  ASSERT_EQ(nrq_glob_request_add_pattern(nullptr, "*"),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_glob_request_run(nullptr),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_glob_request_count(nullptr), int64_t{0});
  ASSERT_EQ(string(nrq_glob_request_entry(nullptr, 0)), string(""));
  // A request whose run fails or was not run reports no entries.
  void* request = nrq_glob_request_create(0);
  ASSERT_NE(request, nullptr);
  ASSERT_EQ(nrq_glob_request_add_pattern(request, "*.txt"), int32_t{0});
  ASSERT_EQ(nrq_glob_request_count(request), int64_t{0});
  nrq_glob_request_free(request);
}
