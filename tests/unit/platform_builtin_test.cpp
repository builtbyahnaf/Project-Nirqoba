// Platform builtin semantic tests: compile-time folding of target and host
// queries, capability checks, comptime evaluation and diagnostics.
#include "test_harness.h"

#include <memory>
#include <string>

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Frontend/Ast.h"
#include "nirqoba/Frontend/Lexer.h"
#include "nirqoba/Frontend/Parser.h"
#include "nirqoba/Frontend/SourceFile.h"
#include "nirqoba/Platform/TargetPlatform.h"
#include "nirqoba/Sema/TypeChecker.h"

using namespace nirq;
using namespace std;

namespace {

struct Analysis {
  DiagnosticEngine diag;
  unique_ptr<Program> program;
  unique_ptr<TypeChecker> checker;
  bool checked = false;
};

TargetPlatform windows_platform() {
  return build_target_platform("x86_64-pc-windows-msvc",
                               "x86_64-pc-windows-msvc");
}

TargetPlatform linux_on_windows_platform() {
  return build_target_platform("x86_64-unknown-linux-gnu",
                               "x86_64-pc-windows-msvc");
}

unique_ptr<Analysis> analyze(const string& source,
                             const TargetPlatform& platform) {
  auto result = make_unique<Analysis>();
  SourceFile file("platform_builtin_test.nrqba", source);
  Lexer lexer(file, result->diag);
  Parser parser(lexer.tokenize(), result->diag, platform);
  result->program = parser.parse_program();
  if (result->program != nullptr && !result->diag.has_errors()) {
    result->checker = make_unique<TypeChecker>(result->diag);
    result->checker->set_target_platform(platform);
    result->checked = result->checker->check(*result->program);
  }
  return result;
}

bool has_code(const DiagnosticEngine& diag, string_view code) {
  for (const Diagnostic& diagnostic : diag.diagnostics()) {
    if (diagnostic.code == code) return true;
  }
  return false;
}

bool has_message_containing(const DiagnosticEngine& diag, string_view needle) {
  for (const Diagnostic& diagnostic : diag.diagnostics()) {
    if (diagnostic.message.find(needle) != string::npos) return true;
  }
  return false;
}

}  // namespace

TEST(PlatformBuiltinTest, FoldsTargetIdentityAndCapabilities) {
  const string source =
      "const string OS_NAME = target_os();\n"
      "const int PTR_BITS = target_pointer_bits();\n"
      "static_assert(target_os() == \"windows\", \"target os\");\n"
      "static_assert(target_arch() == \"x86_64\", \"target arch\");\n"
      "static_assert(target_abi() == \"msvc\", \"target abi\");\n"
      "static_assert(target_endian() == \"little\", \"target endian\");\n"
      "static_assert(target_vendor() == \"pc\", \"target vendor\");\n"
      "static_assert(target_environment() == \"msvc\", \"target environment\");\n"
      "static_assert(target_triple() == \"x86_64-pc-windows-msvc\", "
      "\"target triple\");\n"
      "static_assert(host_os() == \"windows\", \"host os\");\n"
      "static_assert(host_arch() == \"x86_64\", \"host arch\");\n"
      "static_assert(host_triple() == \"x86_64-pc-windows-msvc\", "
      "\"host triple\");\n"
      "static_assert(target_is_host(), \"host build\");\n"
      "static_assert(target_is_cross() == false, \"not cross\");\n"
      "static_assert(has_capability(\"terminal\"), \"terminal\");\n"
      "static_assert(has_capability(\"filesystem\"), \"filesystem\");\n"
      "static_assert(has_capability(\"core\"), \"core is always present\");\n"
      "int function main() {\n"
      "  print(OS_NAME);\n"
      "  print(PTR_BITS);\n"
      "  return 0;\n"
      "}\n";
  auto analysis = analyze(source, windows_platform());
  ASSERT_TRUE(analysis->checked);
  ASSERT_FALSE(analysis->diag.has_errors());
  ASSERT_EQ(analysis->program->consts().size(), 2u);
}

TEST(PlatformBuiltinTest, LinuxTargetIsCrossAndHasNoTerminal) {
  const string source =
      "static_assert(target_os() == \"linux\", \"linux\");\n"
      "static_assert(target_abi() == \"gnu\", \"gnu\");\n"
      "static_assert(target_is_cross(), \"cross\");\n"
      "static_assert(target_is_host() == false, \"not host\");\n"
      "static_assert(host_os() == \"windows\", \"host windows\");\n"
      "static_assert(has_capability(\"filesystem\"), \"filesystem\");\n"
      "static_assert(has_capability(\"terminal\") == false, \"no terminal\");\n"
      "int function main() { return 0; }\n";
  auto analysis = analyze(source, linux_on_windows_platform());
  ASSERT_TRUE(analysis->checked);
  ASSERT_FALSE(analysis->diag.has_errors());
}

TEST(PlatformBuiltinTest, TargetMismatchFailsAssertion) {
  const string source =
      "static_assert(target_os() == \"windows\", \"windows only\");\n"
      "int function main() { return 0; }\n";
  auto analysis = analyze(source, linux_on_windows_platform());
  ASSERT_FALSE(analysis->checked);
  ASSERT_TRUE(has_code(analysis->diag, diag::kTypeMismatch));
  ASSERT_TRUE(has_message_containing(analysis->diag, "windows only"));
}

TEST(PlatformBuiltinTest, CapabilityOverrideChangesBuiltinAnswer) {
  TargetPlatform platform = windows_platform();
  ASSERT_TRUE(platform.has_capability("terminal"));
  platform.capabilities.erase("terminal");
  ASSERT_FALSE(platform.has_capability("terminal"));
  const string source =
      "static_assert(has_capability(\"terminal\") == false, \"terminal removed\");\n"
      "static_assert(has_capability(\"filesystem\"), \"filesystem remains\");\n"
      "int function main() { return 0; }\n";
  auto analysis = analyze(source, platform);
  ASSERT_TRUE(analysis->checked);
  ASSERT_FALSE(analysis->diag.has_errors());
}

TEST(PlatformBuiltinTest, UnknownCapabilityReportsNRQ3047) {
  auto analysis = analyze(
      "int function main() {\n"
      "  print(has_capability(\"gui\"));\n"
      "  return 0;\n"
      "}\n",
      windows_platform());
  ASSERT_FALSE(analysis->checked);
  ASSERT_TRUE(has_code(analysis->diag, diag::kUnknownCapability));
  ASSERT_TRUE(has_message_containing(analysis->diag, "known capabilities"));
}

TEST(PlatformBuiltinTest, HasCapabilityRequiresStringLiteral) {
  auto analysis = analyze(
      "int function main() {\n"
      "  string capability = \"filesystem\";\n"
      "  print(has_capability(capability));\n"
      "  return 0;\n"
      "}\n",
      windows_platform());
  ASSERT_FALSE(analysis->checked);
  ASSERT_TRUE(has_code(analysis->diag, diag::kTypeMismatch));
  ASSERT_TRUE(has_message_containing(analysis->diag, "string literal"));
}

TEST(PlatformBuiltinTest, HasCapabilityRequiresOneArgument) {
  auto analysis = analyze(
      "int function main() {\n"
      "  print(has_capability());\n"
      "  return 0;\n"
      "}\n",
      windows_platform());
  ASSERT_FALSE(analysis->checked);
  ASSERT_TRUE(has_code(analysis->diag, diag::kPrintArity));
}

TEST(PlatformBuiltinTest, ZeroArgumentBuiltinRejectsArguments) {
  auto analysis = analyze(
      "int function main() {\n"
      "  print(target_os(\"windows\"));\n"
      "  return 0;\n"
      "}\n",
      windows_platform());
  ASSERT_FALSE(analysis->checked);
  ASSERT_TRUE(has_code(analysis->diag, diag::kPrintArity));
  ASSERT_TRUE(has_message_containing(analysis->diag, "takes no arguments"));
}

TEST(PlatformBuiltinTest, ComptimeFunctionCallsPlatformBuiltins) {
  const string source =
      "comptime int function pointer_width() {\n"
      "  return target_pointer_bits();\n"
      "}\n"
      "comptime string function target_name() {\n"
      "  return target_os();\n"
      "}\n"
      "static_assert(pointer_width() == 64, \"pointer width\");\n"
      "static_assert(target_name() == \"windows\", \"target name\");\n"
      "const int BITS = pointer_width();\n"
      "int function main() {\n"
      "  print(BITS);\n"
      "  return 0;\n"
      "}\n";
  auto analysis = analyze(source, windows_platform());
  ASSERT_TRUE(analysis->checked);
  ASSERT_FALSE(analysis->diag.has_errors());
}

TEST(PlatformBuiltinTest, CrossTargetReportsVendorEnvironmentAndHostTriple) {
  const string source =
      "static_assert(target_vendor() == \"unknown\", \"vendor\");\n"
      "static_assert(target_environment() == \"gnu\", \"environment\");\n"
      "static_assert(target_arch() == \"x86_64\", \"arch\");\n"
      "static_assert(target_pointer_bits() == 64, \"pointer width\");\n"
      "static_assert(host_arch() == \"x86_64\", \"host arch\");\n"
      "static_assert(host_triple() == \"x86_64-pc-windows-msvc\", "
      "\"host triple\");\n"
      "static_assert(has_capability(\"network\"), \"network\");\n"
      "static_assert(has_capability(\"threading\"), \"threading\");\n"
      "static_assert(has_capability(\"terminal\") == false, \"no terminal\");\n"
      "int function main() { return 0; }\n";
  auto analysis = analyze(source, linux_on_windows_platform());
  ASSERT_TRUE(analysis->checked);
  ASSERT_FALSE(analysis->diag.has_errors());
}

TEST(PlatformBuiltinTest, CrossTargetMismatchFailsAssertion) {
  const string source =
      "static_assert(target_is_host() == false, \"cross\");\n"
      "static_assert(host_os() == \"linux\", \"wrong host assertion\");\n"
      "int function main() { return 0; }\n";
  auto analysis = analyze(source, linux_on_windows_platform());
  ASSERT_FALSE(analysis->checked);
  ASSERT_TRUE(has_code(analysis->diag, diag::kTypeMismatch));
  ASSERT_TRUE(has_message_containing(analysis->diag, "wrong host assertion"));
}

TEST(PlatformBuiltinTest, HasCapabilityRejectsExtraArguments) {
  auto analysis = analyze(
      "int function main() {\n"
      "  print(has_capability(\"core\", \"terminal\"));\n"
      "  return 0;\n"
      "}\n",
      windows_platform());
  ASSERT_FALSE(analysis->checked);
  ASSERT_TRUE(has_code(analysis->diag, diag::kPrintArity));
  ASSERT_TRUE(has_message_containing(analysis->diag, "takes one string literal"));
}

TEST(PlatformBuiltinTest, StaticAssertWithUnknownCapabilityReportsError) {
  auto analysis = analyze(
      "static_assert(has_capability(\"gpu\"), \"discovery\");\n"
      "int function main() { return 0; }\n",
      windows_platform());
  ASSERT_FALSE(analysis->checked);
  ASSERT_TRUE(has_code(analysis->diag, diag::kTypeMismatch));
  ASSERT_TRUE(has_message_containing(analysis->diag, "unknown capability 'gpu'"));
}

TEST(PlatformBuiltinTest, RemovedCapabilityFailsStaticAssert) {
  TargetPlatform platform = windows_platform();
  platform.capabilities.erase("terminal");
  auto analysis = analyze(
      "static_assert(has_capability(\"terminal\"), \"terminal required\");\n"
      "int function main() { return 0; }\n",
      platform);
  ASSERT_FALSE(analysis->checked);
  ASSERT_TRUE(has_code(analysis->diag, diag::kTypeMismatch));
  ASSERT_TRUE(has_message_containing(analysis->diag, "terminal required"));
}

TEST(PlatformBuiltinTest, ComptimeFunctionsUseCapabilities) {
  TargetPlatform platform = windows_platform();
  platform.capabilities.erase("terminal");
  const string source =
      "comptime bool function terminal_available() {\n"
      "  return has_capability(\"terminal\");\n"
      "}\n"
      "comptime int function capability_count() {\n"
      "  if (terminal_available()) { return 2; }\n"
      "  return 1;\n"
      "}\n"
      "static_assert(terminal_available() == false, \"terminal removed\");\n"
      "static_assert(capability_count() == 1, \"comptime branch\");\n"
      "const int COUNT = capability_count();\n"
      "int function main() {\n"
      "  print(COUNT);\n"
      "  return 0;\n"
      "}\n";
  auto analysis = analyze(source, platform);
  ASSERT_TRUE(analysis->checked);
  ASSERT_FALSE(analysis->diag.has_errors());
  ASSERT_EQ(analysis->program->consts().size(), 1u);
}
