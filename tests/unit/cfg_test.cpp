#include "test_harness.h"

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Frontend/Lexer.h"
#include "nirqoba/Frontend/Parser.h"
#include "nirqoba/Frontend/SourceFile.h"
#include "nirqoba/Platform/TargetPlatform.h"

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

TargetPlatform macos_platform() {
  return build_target_platform("x86_64-apple-macosx", "x86_64-pc-windows-msvc");
}

unique_ptr<Program> parse_with(const string& text, const TargetPlatform& platform,
                               DiagnosticEngine& diag) {
  SourceFile src("cfg_test.nrqba", text);
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();
  Parser parser(move(tokens), diag, platform);
  return parser.parse_program();
}

bool has_code(const DiagnosticEngine& diag, string_view code) {
  for (const Diagnostic& diagnostic : diag.diagnostics()) {
    if (diagnostic.code == code) return true;
  }
  return false;
}

}  // namespace

TEST(CfgTest, SelectsDeclarationsForWindowsTarget) {
  const string source =
      "@cfg(os(\"windows\"))\n"
      "public struct WinOnly { int x; }\n"
      "\n"
      "@cfg(os(\"linux\"))\n"
      "public struct LinuxOnly { int y; }\n"
      "\n"
      "@cfg(os(\"windows\"))\n"
      "int function windows_value() { return 7; }\n"
      "\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine diag;
  auto program = parse_with(source, windows_platform(), diag);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(program->structs().size(), 1u);
  ASSERT_EQ(program->structs()[0]->name(), "WinOnly");
  ASSERT_EQ(program->functions().size(), 2u);
  ASSERT_EQ(program->functions()[0]->name(), "windows_value");
}

TEST(CfgTest, SelectsDeclarationsForLinuxTarget) {
  const string source =
      "@cfg(os(\"windows\"))\n"
      "public struct WinOnly { int x; }\n"
      "\n"
      "@cfg(os(\"linux\"))\n"
      "public struct LinuxOnly { int y; }\n"
      "\n"
      "@cfg(os(\"windows\"))\n"
      "int function windows_value() { return 7; }\n"
      "\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine diag;
  auto program = parse_with(source, linux_on_windows_platform(), diag);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(program->structs().size(), 1u);
  ASSERT_EQ(program->structs()[0]->name(), "LinuxOnly");
  ASSERT_EQ(program->functions().size(), 1u);
  ASSERT_EQ(program->functions()[0]->name(), "main");
}

TEST(CfgTest, CapabilityIsDistinctFromOsIdentity) {
  // Linux targets have filesystem capability but not terminal capability.
  const string source =
      "@cfg(capability(\"terminal\"))\n"
      "int function console_ui() { return 1; }\n"
      "\n"
      "@cfg(capability(\"filesystem\"))\n"
      "int function file_io() { return 2; }\n"
      "\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine diag;
  auto linux_program = parse_with(source, linux_on_windows_platform(), diag);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(linux_program->functions().size(), 2u);
  ASSERT_EQ(linux_program->functions()[0]->name(), "file_io");

  DiagnosticEngine win_diag;
  auto win_program = parse_with(source, windows_platform(), win_diag);
  ASSERT_FALSE(win_diag.has_errors());
  ASSERT_EQ(win_program->functions().size(), 3u);
}

TEST(CfgTest, CombinatorsAndMultipleAnnotations) {
  const string source =
      "@cfg(all(os(\"windows\"), arch(\"x86_64\")))\n"
      "int function all_match() { return 1; }\n"
      "\n"
      "@cfg(all(os(\"windows\"), arch(\"aarch64\")))\n"
      "int function all_miss() { return 2; }\n"
      "\n"
      "@cfg(any(os(\"linux\"), capability(\"terminal\")))\n"
      "int function any_match() { return 3; }\n"
      "\n"
      "@cfg(not(capability(\"terminal\")))\n"
      "int function no_terminal() { return 4; }\n"
      "\n"
      "@cfg(os(\"windows\"))\n"
      "@cfg(arch(\"x86_64\"))\n"
      "int function both_annotations() { return 5; }\n"
      "\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine diag;
  auto program = parse_with(source, windows_platform(), diag);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(program->functions().size(), 4u);
  ASSERT_EQ(program->functions()[0]->name(), "all_match");
  ASSERT_EQ(program->functions()[1]->name(), "any_match");
  ASSERT_EQ(program->functions()[2]->name(), "both_annotations");
  ASSERT_EQ(program->functions()[3]->name(), "main");
}

TEST(CfgTest, HostAndTargetPredicatesAreSeparate) {
  const string source =
      "@cfg(host_os(\"windows\"))\n"
      "int function on_windows_host() { return 1; }\n"
      "\n"
      "@cfg(host_arch(\"x86_64\"))\n"
      "int function on_x86_64_host() { return 2; }\n"
      "\n"
      "@cfg(os(\"linux\"))\n"
      "int function on_linux_target() { return 3; }\n"
      "\n"
      "@cfg(host_os(\"linux\"))\n"
      "int function never_here() { return 4; }\n"
      "\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine diag;
  auto program = parse_with(source, linux_on_windows_platform(), diag);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(program->functions().size(), 4u);
  ASSERT_EQ(program->functions()[0]->name(), "on_windows_host");
  ASSERT_EQ(program->functions()[1]->name(), "on_x86_64_host");
  ASSERT_EQ(program->functions()[2]->name(), "on_linux_target");
  ASSERT_EQ(program->functions()[3]->name(), "main");
}

TEST(CfgTest, ExcludedImportIsOmitted) {
  const string source =
      "@cfg(os(\"windows\"))\n"
      "import alpha;\n"
      "@cfg(os(\"linux\"))\n"
      "import beta;\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine win_diag;
  auto win_program = parse_with(source, windows_platform(), win_diag);
  ASSERT_FALSE(win_diag.has_errors());
  ASSERT_EQ(win_program->imports().size(), 1u);
  ASSERT_EQ(win_program->imports()[0]->module_name(), "alpha");

  DiagnosticEngine linux_diag;
  auto linux_program = parse_with(source, linux_on_windows_platform(), linux_diag);
  ASSERT_FALSE(linux_diag.has_errors());
  ASSERT_EQ(linux_program->imports().size(), 1u);
  ASSERT_EQ(linux_program->imports()[0]->module_name(), "beta");
}

TEST(CfgTest, Aarch64AndEndianPredicates) {
  const string source =
      "@cfg(all(arch(\"aarch64\"), endian(\"little\")))\n"
      "int function arm_little() { return 1; }\n"
      "@cfg(endian(\"big\"))\n"
      "int function big_endian() { return 2; }\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine diag;
  const TargetPlatform aarch64 = build_target_platform(
      "aarch64-unknown-linux-gnu", "x86_64-pc-windows-msvc");
  auto program = parse_with(source, aarch64, diag);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(program->functions().size(), 2u);
  ASSERT_EQ(program->functions()[0]->name(), "arm_little");
  ASSERT_EQ(program->functions()[1]->name(), "main");
}

TEST(CfgTest, AbiAndTriplePredicates) {
  const string source =
      "@cfg(all(abi(\"msvc\"), os(\"windows\")))\n"
      "int function msvc_only() { return 1; }\n"
      "@cfg(triple(\"x86_64-pc-windows-msvc\"))\n"
      "int function exact_triple() { return 2; }\n"
      "@cfg(abi(\"gnu\"))\n"
      "int function gnu_only() { return 3; }\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine diag;
  auto program = parse_with(source, windows_platform(), diag);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(program->functions().size(), 3u);
  ASSERT_EQ(program->functions()[0]->name(), "msvc_only");
  ASSERT_EQ(program->functions()[1]->name(), "exact_triple");
}

TEST(CfgTest, VisibilityAndAnnotationsAnyOrder) {
  const string source =
      "@cfg(os(\"windows\"))\n"
      "public @repr(C)\n"
      "struct Packed { int x; }\n"
      "public @cfg(os(\"windows\"))\n"
      "int function mixed() { return 1; }\n"
      "@cfg(os(\"windows\")) private\n"
      "int function hidden() { return 2; }\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine diag;
  auto program = parse_with(source, windows_platform(), diag);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(program->structs().size(), 1u);
  ASSERT_EQ(program->functions().size(), 3u);
}

TEST(CfgTest, UnknownPredicateReportsNRQ2015) {
  DiagnosticEngine diag;
  auto program = parse_with(
      "@cfg(os_and_version(\"windows\"))\n"
      "int function main() { return 0; }\n",
      windows_platform(), diag);
  ASSERT_TRUE(diag.has_errors());
  ASSERT_TRUE(has_code(diag, diag::kInvalidCfgPredicate));
  ASSERT_TRUE(program != nullptr);
}

TEST(CfgTest, UnknownCfgCapabilityReportsNRQ2016) {
  DiagnosticEngine diag;
  parse_with(
      "@cfg(capability(\"gui\"))\n"
      "int function main() { return 0; }\n",
      windows_platform(), diag);
  ASSERT_TRUE(diag.has_errors());
  ASSERT_TRUE(has_code(diag, diag::kUnknownCfgCapability));
}

TEST(CfgTest, UnlikeOsInCfgIsInvalid) {
  DiagnosticEngine diag;
  parse_with(
      "@cfg(os(\"plan9\"))\n"
      "int function main() { return 0; }\n",
      windows_platform(), diag);
  ASSERT_TRUE(diag.has_errors());
  ASSERT_TRUE(has_code(diag, diag::kInvalidCfgPredicate));
}

TEST(CfgTest, ExcludedDeclarationStillReportsSyntaxErrors) {
  DiagnosticEngine diag;
  parse_with(
      "@cfg(os(\"linux\"))\n"
      "int function broken( { return 0; }\n"
      "int function main() { return 0; }\n",
      windows_platform(), diag);
  ASSERT_TRUE(diag.has_errors());
}

TEST(CfgTest, ExcludedAliasAndConstDoNotRegisterParserState) {
  const string source =
      "@cfg(os(\"linux\"))\n"
      "type Word = int;\n"
      "@cfg(os(\"windows\"))\n"
      "type Word = int;\n"
      "@cfg(os(\"linux\"))\n"
      "const int LIMIT = 3;\n"
      "@cfg(os(\"windows\"))\n"
      "const int LIMIT = 4;\n"
      "int function main() { return LIMIT; }\n";
  DiagnosticEngine diag;
  auto program = parse_with(source, windows_platform(), diag);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(program->type_aliases().size(), 1u);
  ASSERT_EQ(program->consts().size(), 1u);
  ASSERT_EQ(program->consts()[0]->name(), "LIMIT");
}

TEST(CfgTest, ExcludedClassDoesNotDesugarMethods) {
  const string source =
      "@cfg(os(\"linux\"))\n"
      "class Ghost {\n"
      "    int value;\n"
      "    function get() -> int { return self.value; }\n"
      "}\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine diag;
  auto program = parse_with(source, windows_platform(), diag);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(program->classes().size(), 0u);
  ASSERT_EQ(program->functions().size(), 1u);
}

TEST(CfgTest, UnsupportedTargetKeepsOnlyCoreCapability) {
  const string source =
      "@cfg(capability(\"core\"))\n"
      "int function core_ok() { return 1; }\n"
      "@cfg(capability(\"filesystem\"))\n"
      "int function fs_gone() { return 2; }\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine diag;
  auto program = parse_with(source, macos_platform(), diag);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(program->functions().size(), 2u);
  ASSERT_EQ(program->functions()[0]->name(), "core_ok");
}

TEST(CfgTest, ExcludedStaticAssertIsNotRegistered) {
  const string source =
      "@cfg(os(\"linux\"))\n"
      "static_assert(false, \"never evaluated on windows\");\n"
      "@cfg(os(\"windows\"))\n"
      "static_assert(true, \"windows only\");\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine diag;
  auto program = parse_with(source, windows_platform(), diag);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(program->static_asserts().size(), 1u);
  ASSERT_EQ(program->static_asserts()[0].message, string("windows only"));
}

TEST(CfgTest, ExcludedExternFunctionIsNotRegistered) {
  const string source =
      "@cfg(os(\"linux\"))\n"
      "extern \"C\" int32 function getpid();\n"
      "@cfg(os(\"windows\"))\n"
      "extern \"C\" int32 function GetCurrentProcessId();\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine win_diag;
  auto win_program = parse_with(source, windows_platform(), win_diag);
  ASSERT_FALSE(win_diag.has_errors());
  ASSERT_EQ(win_program->functions().size(), 2u);
  ASSERT_EQ(win_program->functions()[0]->name(), "GetCurrentProcessId");

  DiagnosticEngine linux_diag;
  auto linux_program =
      parse_with(source, linux_on_windows_platform(), linux_diag);
  ASSERT_FALSE(linux_diag.has_errors());
  ASSERT_EQ(linux_program->functions().size(), 2u);
  ASSERT_EQ(linux_program->functions()[0]->name(), "getpid");
}

TEST(CfgTest, ExcludedImplDoesNotDesugarMethods) {
  const string source =
      "struct Guard { int id; }\n"
      "@cfg(os(\"linux\"))\n"
      "impl Drop for Guard {\n"
      "    void function drop() { print(self.id); }\n"
      "}\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine diag;
  auto program = parse_with(source, windows_platform(), diag);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(program->impls().size(), 0u);
  ASSERT_EQ(program->impl_methods().size(), 0u);
  ASSERT_EQ(program->functions().size(), 1u);
}

TEST(CfgTest, NestedCombinatorsEvaluateToWindows) {
  const string source =
      "@cfg(not(any(os(\"linux\"), os(\"macos\"))))\n"
      "int function desktop_windows() { return 1; }\n"
      "@cfg(any(all(os(\"linux\"), arch(\"x86_64\")), "
      "all(os(\"windows\"), arch(\"aarch64\"))))\n"
      "int function odd_target() { return 2; }\n"
      "@cfg(all(not(os(\"linux\")), not(os(\"macos\")), os(\"windows\")))\n"
      "int function windows_too() { return 3; }\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine diag;
  auto program = parse_with(source, windows_platform(), diag);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(program->functions().size(), 3u);
  ASSERT_EQ(program->functions()[0]->name(), "desktop_windows");
  ASSERT_EQ(program->functions()[1]->name(), "windows_too");
  ASSERT_EQ(program->functions()[2]->name(), "main");
}

TEST(CfgTest, MalformedPredicateArgumentsReportNRQ2015) {
  const vector<string> cases = {
      "@cfg(all())\nint function main() { return 0; }\n",
      "@cfg(not())\nint function main() { return 0; }\n",
      "@cfg(os(1))\nint function main() { return 0; }\n",
      "@cfg(os)\nint function main() { return 0; }\n",
      "@cfg(not(os(\"windows\"), os(\"linux\")))\n"
      "int function main() { return 0; }\n",
  };
  for (const string& source : cases) {
    DiagnosticEngine diag;
    parse_with(source, windows_platform(), diag);
    ASSERT_TRUE(diag.has_errors());
    ASSERT_TRUE(has_code(diag, diag::kInvalidCfgPredicate));
  }
}

TEST(CfgTest, InvalidArchAbiEndianReportNRQ2015) {
  const vector<string> cases = {
      "@cfg(arch(\"amd64\"))\nint function main() { return 0; }\n",
      "@cfg(abi(\"elf\"))\nint function main() { return 0; }\n",
      "@cfg(endian(\"middle\"))\nint function main() { return 0; }\n",
  };
  for (const string& source : cases) {
    DiagnosticEngine diag;
    parse_with(source, windows_platform(), diag);
    ASSERT_TRUE(diag.has_errors());
    ASSERT_TRUE(has_code(diag, diag::kInvalidCfgPredicate));
  }
}

TEST(CfgTest, ReprCAndCfgCombineInEitherOrder) {
  const string source =
      "@repr(C)\n"
      "@cfg(os(\"windows\"))\n"
      "struct First { int x; }\n"
      "@cfg(os(\"windows\"))\n"
      "@repr(C)\n"
      "struct Second { int x; }\n"
      "@cfg(os(\"linux\"))\n"
      "@repr(C)\n"
      "struct Ghost { int x; }\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine diag;
  auto program = parse_with(source, windows_platform(), diag);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(program->structs().size(), 2u);
  ASSERT_TRUE(program->structs()[0]->is_repr_c());
  ASSERT_TRUE(program->structs()[1]->is_repr_c());
}

TEST(CfgTest, CapabilityOverrideDrivesCfgSelection) {
  const string source =
      "@cfg(capability(\"terminal\"))\n"
      "int function terminal_only() { return 1; }\n"
      "@cfg(not(capability(\"terminal\")))\n"
      "int function portable_only() { return 2; }\n"
      "int function main() { return 0; }\n";

  TargetPlatform windows = windows_platform();
  windows.capabilities.erase("terminal");
  DiagnosticEngine removed_diag;
  auto removed = parse_with(source, windows, removed_diag);
  ASSERT_FALSE(removed_diag.has_errors());
  ASSERT_EQ(removed->functions().size(), 2u);
  ASSERT_EQ(removed->functions()[0]->name(), "portable_only");

  TargetPlatform linux = linux_on_windows_platform();
  linux.capabilities.insert("terminal");
  DiagnosticEngine added_diag;
  auto added = parse_with(source, linux, added_diag);
  ASSERT_FALSE(added_diag.has_errors());
  ASSERT_EQ(added->functions().size(), 2u);
  ASSERT_EQ(added->functions()[0]->name(), "terminal_only");
}

TEST(CfgTest, ExcludedComptimeFunctionIsNotRegistered) {
  const string source =
      "@cfg(os(\"linux\"))\n"
      "comptime int function linux_comptime() { return target_pointer_bits(); }\n"
      "@cfg(os(\"windows\"))\n"
      "comptime int function windows_comptime() { return target_pointer_bits(); }\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine diag;
  auto program = parse_with(source, windows_platform(), diag);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(program->functions().size(), 2u);
  ASSERT_EQ(program->functions()[0]->name(), "windows_comptime");
  ASSERT_TRUE(program->functions()[0]->is_comptime());
}

TEST(CfgTest, NestedStructFieldsFilteredByTarget) {
  const string source =
      "public struct Handle {\n"
      "    public int tag;\n"
      "    @cfg(os(\"windows\"))\n"
      "    public int handle;\n"
      "    @cfg(os(\"linux\"))\n"
      "    public int fd;\n"
      "    @cfg(os(\"windows\"))\n"
      "    public ptr byte reserved;\n"
      "}\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine windows_diag;
  auto windows_program = parse_with(source, windows_platform(), windows_diag);
  ASSERT_FALSE(windows_diag.has_errors());
  ASSERT_EQ(windows_program->structs().size(), 1u);
  const auto& windows_fields = windows_program->structs()[0]->fields();
  ASSERT_EQ(windows_fields.size(), 3u);
  ASSERT_EQ(windows_fields[0].name, "tag");
  ASSERT_EQ(windows_fields[1].name, "handle");
  ASSERT_EQ(windows_fields[2].name, "reserved");
  ASSERT_EQ(windows_fields[2].visibility, Visibility::Public);

  DiagnosticEngine linux_diag;
  auto linux_program = parse_with(source, linux_on_windows_platform(), linux_diag);
  ASSERT_FALSE(linux_diag.has_errors());
  const auto& linux_fields = linux_program->structs()[0]->fields();
  ASSERT_EQ(linux_fields.size(), 2u);
  ASSERT_EQ(linux_fields[0].name, "tag");
  ASSERT_EQ(linux_fields[1].name, "fd");
}

TEST(CfgTest, NestedStructFieldConflictReportsNRQ2018) {
  const string source =
      "public struct Config {\n"
      "    @cfg(os(\"windows\")) public int value;\n"
      "    @cfg(not(os(\"linux\"))) public int value;\n"
      "}\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine diag;
  parse_with(source, windows_platform(), diag);
  ASSERT_TRUE(diag.has_errors());
  ASSERT_TRUE(has_code(diag, diag::kConflictingCfgDeclaration));
  bool mentions_field = false;
  for (const Diagnostic& diagnostic : diag.diagnostics()) {
    if (diagnostic.message.find("field") != string::npos &&
        diagnostic.message.find("both active") != string::npos) {
      mentions_field = true;
    }
  }
  ASSERT_TRUE(mentions_field);
}

TEST(CfgTest, NestedClassMembersFilteredAndOrdered) {
  const string source =
      "class PlatformFile {\n"
      "    public int fd;\n"
      "    @cfg(os(\"windows\")) public ptr byte handle;\n"
      "    @cfg(os(\"linux\")) public int linux_fd;\n"
      "    public int function open() { return self.fd; }\n"
      "    @cfg(os(\"windows\")) public int function lock() { return 1; }\n"
      "    @cfg(os(\"linux\")) public int function poll() { return 2; }\n"
      "}\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine windows_diag;
  auto windows_program = parse_with(source, windows_platform(), windows_diag);
  ASSERT_FALSE(windows_diag.has_errors());
  ASSERT_EQ(windows_program->classes().size(), 1u);
  const auto& windows_fields = windows_program->classes()[0]->fields();
  ASSERT_EQ(windows_fields.size(), 2u);
  ASSERT_EQ(windows_fields[0].name, "fd");
  ASSERT_EQ(windows_fields[1].name, "handle");
  vector<string> windows_methods;
  for (const Program::MethodLink& method : windows_program->methods())
    windows_methods.push_back(method.method_name);
  ASSERT_EQ(windows_methods.size(), 2u);
  ASSERT_EQ(windows_methods[0], "open");
  ASSERT_EQ(windows_methods[1], "lock");

  DiagnosticEngine linux_diag;
  auto linux_program = parse_with(source, linux_on_windows_platform(), linux_diag);
  ASSERT_FALSE(linux_diag.has_errors());
  const auto& linux_fields = linux_program->classes()[0]->fields();
  ASSERT_EQ(linux_fields.size(), 2u);
  ASSERT_EQ(linux_fields[1].name, "linux_fd");
  vector<string> linux_methods;
  for (const Program::MethodLink& method : linux_program->methods())
    linux_methods.push_back(method.method_name);
  ASSERT_EQ(linux_methods.size(), 2u);
  ASSERT_EQ(linux_methods[0], "open");
  ASSERT_EQ(linux_methods[1], "poll");
}

TEST(CfgTest, NestedEnumVariantsFilteredByTarget) {
  const string source =
      "public enum Mode {\n"
      "    Common,\n"
      "    @cfg(os(\"windows\"))\n"
      "    WindowsOnly,\n"
      "    @cfg(os(\"linux\"))\n"
      "    LinuxOnly,\n"
      "}\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine windows_diag;
  auto windows_program = parse_with(source, windows_platform(), windows_diag);
  ASSERT_FALSE(windows_diag.has_errors());
  const auto& windows_variants = windows_program->enums()[0]->enumerators();
  ASSERT_EQ(windows_variants.size(), 2u);
  ASSERT_EQ(windows_variants[0].name, "Common");
  ASSERT_EQ(windows_variants[1].name, "WindowsOnly");

  DiagnosticEngine linux_diag;
  auto linux_program = parse_with(source, linux_on_windows_platform(), linux_diag);
  ASSERT_FALSE(linux_diag.has_errors());
  const auto& linux_variants = linux_program->enums()[0]->enumerators();
  ASSERT_EQ(linux_variants.size(), 2u);
  ASSERT_EQ(linux_variants[1].name, "LinuxOnly");
}

TEST(CfgTest, NestedInterfaceMembersFilteredByTarget) {
  const string source =
      "public interface PlatformFile {\n"
      "    type Handle;\n"
      "    @cfg(os(\"windows\")) type WindowsHandle;\n"
      "    @cfg(os(\"linux\")) type LinuxHandle;\n"
      "    int function open();\n"
      "    @cfg(os(\"windows\")) int function lock();\n"
      "    @cfg(os(\"linux\")) int function poll();\n"
      "}\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine windows_diag;
  auto windows_program = parse_with(source, windows_platform(), windows_diag);
  ASSERT_FALSE(windows_diag.has_errors());
  const InterfaceDecl& windows_iface = *windows_program->interfaces()[0];
  ASSERT_EQ(windows_iface.associated_types().size(), 2u);
  ASSERT_EQ(windows_iface.associated_types()[0].name, "Handle");
  ASSERT_EQ(windows_iface.associated_types()[1].name, "WindowsHandle");
  ASSERT_EQ(windows_iface.methods().size(), 2u);
  ASSERT_EQ(windows_iface.methods()[0]->name(), "open");
  ASSERT_EQ(windows_iface.methods()[1]->name(), "lock");

  DiagnosticEngine linux_diag;
  auto linux_program = parse_with(source, linux_on_windows_platform(), linux_diag);
  ASSERT_FALSE(linux_diag.has_errors());
  const InterfaceDecl& linux_iface = *linux_program->interfaces()[0];
  ASSERT_EQ(linux_iface.associated_types().size(), 2u);
  ASSERT_EQ(linux_iface.associated_types()[1].name, "LinuxHandle");
  ASSERT_EQ(linux_iface.methods().size(), 2u);
  ASSERT_EQ(linux_iface.methods()[1]->name(), "poll");
}

TEST(CfgTest, NestedImplMembersFilteredAndRecorded) {
  const string source =
      "public interface PlatformFile {\n"
      "    int function open();\n"
      "    @cfg(os(\"windows\")) int function lock();\n"
      "}\n"
      "public struct WinFile { public int fd; }\n"
      "impl PlatformFile for WinFile {\n"
      "    int function open() { return self.fd; }\n"
      "    @cfg(os(\"windows\")) int function lock() { return 1; }\n"
      "}\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine diag;
  auto program = parse_with(source, linux_on_windows_platform(), diag);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(program->impls().size(), 1u);
  vector<string> impl_methods;
  for (const Program::ImplMethodLink& link : program->impl_methods())
    impl_methods.push_back(link.method_name);
  ASSERT_EQ(impl_methods.size(), 1u);
  ASSERT_EQ(impl_methods[0], "open");
  bool recorded_lock = false;
  for (const Program::ExcludedDecl& excluded : program->excluded_decls()) {
    if (excluded.kind == "method" && excluded.name == "WinFile.lock" &&
        excluded.predicate == "@cfg(os(\"windows\"))") {
      recorded_lock = true;
    }
  }
  ASSERT_TRUE(recorded_lock);
}

TEST(CfgTest, NestedInvalidPredicateReportsNRQ2015) {
  const string source =
      "public struct Config {\n"
      "    @cfg(windows) public int value;\n"
      "}\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine diag;
  parse_with(source, windows_platform(), diag);
  ASSERT_TRUE(diag.has_errors());
  ASSERT_TRUE(has_code(diag, diag::kInvalidCfgPredicate));
  bool mentions_unknown = false;
  for (const Diagnostic& diagnostic : diag.diagnostics()) {
    if (diagnostic.message.find("unknown '@cfg' predicate 'windows'") !=
        string::npos) {
      mentions_unknown = true;
    }
  }
  ASSERT_TRUE(mentions_unknown);
}

TEST(CfgTest, ExcludedDeclarationsRecordKindNameAndPredicate) {
  const string source =
      "@cfg(os(\"linux\"))\n"
      "public struct PlatformFile { public int fd; }\n"
      "public class Config {\n"
      "    public int tag;\n"
      "    @cfg(os(\"linux\")) public int fd;\n"
      "    @cfg(os(\"linux\")) public int function open() { return 1; }\n"
      "}\n"
      "@cfg(os(\"linux\"))\n"
      "int function platform_only() { return 1; }\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine diag;
  auto program = parse_with(source, windows_platform(), diag);
  ASSERT_FALSE(diag.has_errors());
  bool struct_record = false;
  bool field_record = false;
  bool method_record = false;
  bool function_record = false;
  for (const Program::ExcludedDecl& excluded : program->excluded_decls()) {
    if (excluded.name == "PlatformFile" && excluded.kind == "struct" &&
        excluded.predicate == "@cfg(os(\"linux\"))")
      struct_record = true;
    if (excluded.name == "Config.fd" && excluded.kind == "field")
      field_record = true;
    if (excluded.name == "Config.open" && excluded.kind == "method")
      method_record = true;
    if (excluded.name == "platform_only" && excluded.kind == "function")
      function_record = true;
  }
  ASSERT_TRUE(struct_record);
  ASSERT_TRUE(field_record);
  ASSERT_TRUE(method_record);
  ASSERT_TRUE(function_record);
}

TEST(CfgTest, NewPredicatesEvaluateVendorEnvironmentPointerBitsHostAbiAndConfig) {
  const string source =
      "@cfg(all(vendor(\"pc\"), environment(\"msvc\"), pointer_bits(64), "
      "host_abi(\"msvc\"), config(\"use_alt\")))\n"
      "int function configured() { return 1; }\n"
      "@cfg(not(config(\"use_alt\")))\n"
      "int function fallback() { return 2; }\n"
      "@cfg(any(pointer_bits(32), config(\"use_alt\")))\n"
      "int function either() { return 3; }\n"
      "int function main() { return 0; }\n";
  TargetPlatform platform = windows_platform();
  platform.cfg_symbols.insert("use_alt");
  DiagnosticEngine diag;
  auto program = parse_with(source, platform, diag);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(program->functions().size(), 3u);
  ASSERT_EQ(program->functions()[0]->name(), "configured");
  ASSERT_EQ(program->functions()[1]->name(), "either");
  ASSERT_EQ(program->functions()[2]->name(), "main");
}

TEST(CfgTest, PointerBitsRequiresIntegerLiteral) {
  const string source =
      "@cfg(pointer_bits(\"64\"))\n"
      "int function main() { return 0; }\n";
  DiagnosticEngine diag;
  parse_with(source, windows_platform(), diag);
  ASSERT_TRUE(diag.has_errors());
  ASSERT_TRUE(has_code(diag, diag::kInvalidCfgPredicate));
  bool mentions_integer = false;
  for (const Diagnostic& diagnostic : diag.diagnostics()) {
    if (diagnostic.message.find("expected an integer literal argument") !=
        string::npos) {
      mentions_integer = true;
    }
  }
  ASSERT_TRUE(mentions_integer);
}

TEST(CfgTest, CfgSymbolsValidateAndFormatDeterministically) {
  string error;
  ASSERT_TRUE(parse_cfg_symbol_name("use_simd", error));
  ASSERT_TRUE(parse_cfg_symbol_name("_internal2", error));
  ASSERT_FALSE(parse_cfg_symbol_name("1bad", error));
  ASSERT_TRUE(error.find("expected a name starting with a letter or '_'") !=
              string::npos);
  ASSERT_FALSE(parse_cfg_symbol_name("", error));

  TargetPlatform platform = windows_platform();
  const string without_symbols = format_target_platform(platform);
  ASSERT_TRUE(without_symbols.find("cfg-symbols:") == string::npos);
  ASSERT_TRUE(without_symbols.find("time, tls\n") != string::npos);
  platform.cfg_symbols.insert("use_alt");
  platform.cfg_symbols.insert("use_simd");
  const string with_symbols = format_target_platform(platform);
  ASSERT_TRUE(with_symbols.find("cfg-symbols: use_alt, use_simd\n") !=
              string::npos);
}
