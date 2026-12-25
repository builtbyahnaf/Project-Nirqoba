#include "test_harness.h"

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Frontend/Lexer.h"
#include "nirqoba/Frontend/Parser.h"
#include "nirqoba/Frontend/SourceFile.h"
#include "nirqoba/Platform/TargetPlatform.h"
#include "nirqoba/Sema/TypeChecker.h"

using namespace nirq;
using namespace std;

namespace {

TargetPlatform windows_platform() {
  return build_target_platform("x86_64-pc-windows-msvc",
                               "x86_64-pc-windows-msvc");
}

TargetPlatform linux_on_windows_platform() {
  return build_target_platform("x86_64-unknown-linux-gnu",
                               "x86_64-pc-windows-msvc");
}

bool check_with(const string& text, const TargetPlatform& platform,
                DiagnosticEngine& diag) {
  SourceFile src("cfg_semantics_test.nrqba", text);
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();
  Parser parser(move(tokens), diag, platform);
  auto program = parser.parse_program();
  if (!program || diag.has_errors()) return false;
  TypeChecker checker(diag);
  checker.set_target_platform(platform);
  return checker.check(*program) && !diag.has_errors();
}

bool has_code(const DiagnosticEngine& diag, string_view code) {
  for (const Diagnostic& diagnostic : diag.diagnostics()) {
    if (diagnostic.code == code) return true;
  }
  return false;
}

}  // namespace

TEST(CfgSemanticsTest, ConditionalFieldsDefineTargetSpecificStructCatalog) {
  const string source =
      "@repr(C)\n"
      "public struct PlatformHandle {\n"
      "    public int tag;\n"
      "    @cfg(os(\"windows\"))\n"
      "    public int handle;\n"
      "    @cfg(os(\"linux\"))\n"
      "    public int fd;\n"
      "    @cfg(os(\"windows\"))\n"
      "    public ptr byte reserved;\n"
      "}\n"
      "int function main() {\n"
      "    let PlatformHandle h = PlatformHandle { tag: 1, handle: 2, reserved: NULL };\n"
      "    return h.tag;\n"
      "}\n";

  DiagnosticEngine windows_diag;
  SourceFile windows_src("windows.nrqba", source);
  Lexer windows_lexer(windows_src, windows_diag);
  Parser windows_parser(windows_lexer.tokenize(), windows_diag,
                        windows_platform());
  auto windows_program = windows_parser.parse_program();
  ASSERT_TRUE(windows_program != nullptr);
  TypeChecker windows_checker(windows_diag);
  windows_checker.set_target_platform(windows_platform());
  ASSERT_TRUE(windows_checker.check(*windows_program));
  const auto windows_table = windows_checker.struct_field_table();
  const auto windows_found = windows_table.find("PlatformHandle");
  ASSERT_TRUE(windows_found != windows_table.end());
  ASSERT_EQ(windows_found->second.size(), 3u);
  ASSERT_EQ(windows_found->second[0].first, "tag");
  ASSERT_EQ(windows_found->second[1].first, "handle");
  ASSERT_EQ(windows_found->second[2].first, "reserved");

  const string linux_source =
      "@repr(C)\n"
      "public struct PlatformHandle {\n"
      "    public int tag;\n"
      "    @cfg(os(\"windows\"))\n"
      "    public int handle;\n"
      "    @cfg(os(\"linux\"))\n"
      "    public int fd;\n"
      "    @cfg(os(\"windows\"))\n"
      "    public ptr byte reserved;\n"
      "}\n"
      "int function main() {\n"
      "    let PlatformHandle h = PlatformHandle { tag: 1, fd: 2 };\n"
      "    return h.tag;\n"
      "}\n";
  DiagnosticEngine linux_diag;
  SourceFile linux_src("linux.nrqba", linux_source);
  Lexer linux_lexer(linux_src, linux_diag);
  Parser linux_parser(linux_lexer.tokenize(), linux_diag,
                      linux_on_windows_platform());
  auto linux_program = linux_parser.parse_program();
  ASSERT_TRUE(linux_program != nullptr);
  TypeChecker linux_checker(linux_diag);
  linux_checker.set_target_platform(linux_on_windows_platform());
  ASSERT_TRUE(linux_checker.check(*linux_program));
  const auto linux_table = linux_checker.struct_field_table();
  const auto linux_found = linux_table.find("PlatformHandle");
  ASSERT_TRUE(linux_found != linux_table.end());
  ASSERT_EQ(linux_found->second.size(), 2u);
  ASSERT_EQ(linux_found->second[0].first, "tag");
  ASSERT_EQ(linux_found->second[1].first, "fd");
}

TEST(CfgSemanticsTest, ExcludedDeclarationsProduceNRQ2017InSemanticAnalysis) {
  const string source =
      "@cfg(os(\"linux\"))\n"
      "public struct PlatformFile { public int fd; }\n"
      "public struct Config {\n"
      "    public int tag;\n"
      "    @cfg(os(\"linux\"))\n"
      "    public int extra;\n"
      "}\n"
      "@cfg(os(\"linux\"))\n"
      "int function platform_only() { return 1; }\n"
      "int function main() {\n"
      "    let Config config = Config { tag: 1 };\n"
      "    print(config.extra);\n"
      "    let PlatformFile file = PlatformFile { fd: 1 };\n"
      "    return platform_only();\n"
      "}\n";
  DiagnosticEngine diag;
  ASSERT_FALSE(check_with(source, windows_platform(), diag));
  ASSERT_TRUE(has_code(diag, diag::kNoActiveCfgDeclaration));
  int count = 0;
  for (const Diagnostic& diagnostic : diag.diagnostics()) {
    if (diagnostic.code == diag::kNoActiveCfgDeclaration) ++count;
  }
  ASSERT_EQ(count, 3);
  bool mentions_field = false;
  bool mentions_struct = false;
  bool mentions_function = false;
  for (const Diagnostic& diagnostic : diag.diagnostics()) {
    if (diagnostic.code != diag::kNoActiveCfgDeclaration) continue;
    if (diagnostic.message.find("field 'Config.extra'") != string::npos &&
        diagnostic.message.find("excluded by @cfg(os(\"linux\"))") !=
            string::npos)
      mentions_field = true;
    if (diagnostic.message.find("struct 'PlatformFile'") != string::npos &&
        diagnostic.message.find("excluded by @cfg(os(\"linux\"))") !=
            string::npos)
      mentions_struct = true;
    if (diagnostic.message.find("function 'platform_only'") != string::npos &&
        diagnostic.message.find("excluded by @cfg(os(\"linux\"))") !=
            string::npos)
      mentions_function = true;
  }
  ASSERT_TRUE(mentions_field);
  ASSERT_TRUE(mentions_struct);
  ASSERT_TRUE(mentions_function);
}

TEST(CfgSemanticsTest, ExcludedInterfaceMethodDoesNotBreakWindowsConformance) {
  const string source =
      "public interface PlatformFile {\n"
      "    int function open();\n"
      "    @cfg(os(\"windows\")) int function lock();\n"
      "    @cfg(os(\"linux\")) int function poll();\n"
      "}\n"
      "public struct WinFile { public int fd; }\n"
      "impl PlatformFile for WinFile {\n"
      "    int function open() { return self.fd; }\n"
      "    @cfg(os(\"windows\")) int function lock() { return 1; }\n"
      "}\n"
      "int function main() { return 0; }\n";

  DiagnosticEngine windows_diag;
  ASSERT_TRUE(check_with(source, windows_platform(), windows_diag));

  DiagnosticEngine linux_diag;
  ASSERT_FALSE(check_with(source, linux_on_windows_platform(), linux_diag));
  bool reports_missing_poll = false;
  for (const Diagnostic& diagnostic : linux_diag.diagnostics()) {
    if (diagnostic.message.find("does not implement 'poll'") != string::npos)
      reports_missing_poll = true;
  }
  ASSERT_TRUE(reports_missing_poll);
}

TEST(CfgSemanticsTest, ConditionalGenericOverloadsStayDistinctBySignature) {
  const string source =
      "@cfg(os(\"windows\"))\n"
      "int function classify<T>(T value) { return 1; }\n"
      "@cfg(os(\"windows\"))\n"
      "int function classify<T>(T value, int extra) { return extra + 1; }\n"
      "@cfg(os(\"linux\"))\n"
      "int function classify<T>(T value) { return 3; }\n"
      "int function main() {\n"
      "    print(classify(5));\n"
      "    print(classify(5, 2));\n"
      "    return 0;\n"
      "}\n";
  DiagnosticEngine windows_diag;
  ASSERT_TRUE(check_with(source, windows_platform(), windows_diag));

  const string linux_only_one =
      "@cfg(os(\"linux\"))\n"
      "int function classify<T>(T value) { return 1; }\n"
      "int function main() {\n"
      "    print(classify(5, 2));\n"
      "    return 0;\n"
      "}\n";
  DiagnosticEngine linux_diag;
  ASSERT_FALSE(check_with(linux_only_one, linux_on_windows_platform(),
                          linux_diag));
  bool reports_arity = false;
  for (const Diagnostic& diagnostic : linux_diag.diagnostics()) {
    if (diagnostic.message.find("expects 1 argument, but 2 were given") !=
        string::npos)
      reports_arity = true;
  }
  ASSERT_TRUE(reports_arity);
}
