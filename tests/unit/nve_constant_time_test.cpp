// NVE Phase 11 (1.221-beta) constant-time verification unit tests:
//   - NRQ3067 / NRQ4115 diagnostic catalog entries
//   - Parser metadata and validation for @constant_time
//   - ConstantTimeVerifier: secret-tainted branches, indexes, loop bounds,
//     timing-sensitive sinks, variable-latency operations, declassification,
//     interprocedural propagation, unknown/external/indirect calls, recursion,
//     and async state machines.

#include "test_harness.h"

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "nirqoba/Diagnostics/Diagnostic.h"
#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Frontend/Ast.h"
#include "nirqoba/Frontend/Lexer.h"
#include "nirqoba/Frontend/Parser.h"
#include "nirqoba/Frontend/SourceFile.h"
#include "nirqoba/NVE/ConstantTimeVerifier.h"
#include "nirqoba/NVE/Policy.h"

using namespace nirq;

namespace {

std::unique_ptr<Program> parse_source(const std::string& code,
                                      DiagnosticEngine& diag) {
  SourceFile source("nve_constant_time_unit.nrqba", code);
  Lexer lexer(source, diag);
  Parser parser(lexer.tokenize(), diag);
  return parser.parse_program();
}

const FunctionDecl* find_function(const Program& program,
                                  const std::string& name) {
  for (const auto& function : program.functions()) {
    if (function && function->name() == name) return function.get();
  }
  return nullptr;
}

bool has_diagnostic_code(const DiagnosticEngine& diag,
                         const std::string& code) {
  for (const Diagnostic& diagnostic : diag.diagnostics()) {
    if (diagnostic.code == code) return true;
  }
  return false;
}

bool message_contains(const DiagnosticEngine& diag, const std::string& needle) {
  for (const Diagnostic& diagnostic : diag.diagnostics()) {
    if (diagnostic.message.find(needle) != std::string::npos) return true;
  }
  return false;
}

struct VerifierRun {
  DiagnosticEngine diag;
  std::unique_ptr<Program> program;
  std::size_t findings = 0;
  std::size_t functions_analyzed = 0;
  std::size_t contradictions = 0;
  std::size_t advisories = 0;
  std::size_t timing_risks = 0;
};

VerifierRun run_verifier(const std::string& code,
                         nve::NvePolicyMode mode = nve::NvePolicyMode::Advisory) {
  VerifierRun out;
  out.program = parse_source(code, out.diag);
  if (!out.program || out.diag.has_errors()) return out;

  std::unordered_map<std::string, const FunctionDecl*> sym_decls;
  std::unordered_map<const FunctionDecl*, std::string> decl_syms;
  for (const auto& fn : out.program->functions()) {
    if (!fn) continue;
    sym_decls[fn->name()] = fn.get();
    decl_syms[fn.get()] = fn->name();
  }

  nve::ConstantTimeVerifier verifier(out.diag, std::move(sym_decls),
                                     std::move(decl_syms));
  nve::NvePolicy policy;
  policy.mode = mode;
  verifier.set_policy(policy);

  out.findings = verifier.run({out.program.get()});
  out.functions_analyzed = verifier.functions_analyzed();
  out.contradictions = verifier.contradictions_reported();
  out.advisories = verifier.advisories_reported();
  out.timing_risks = verifier.timing_risks_detected();
  return out;
}

}  // namespace

// ---------------------------------------------------------------------------
// 1. Advisory Catalog Entry
// ---------------------------------------------------------------------------

TEST(NveConstantTime, AdvisoryCatalogEntry) {
  ASSERT_EQ(std::string(diag::kConstantTimeViolation), std::string("NRQ3067"));
  const WarningDescriptor* descriptor =
      find_warning_descriptor(diag::kSecurityAdvisoryConstantTime);
  ASSERT_TRUE(descriptor != nullptr);
  ASSERT_EQ(std::string(descriptor->code), std::string("NRQ4115"));
  ASSERT_TRUE(descriptor->security);
  ASSERT_TRUE(descriptor->level == WarningLevel::High);
  ASSERT_TRUE(!descriptor->summary.empty());
}

// ---------------------------------------------------------------------------
// 2. Parser Tests
// ---------------------------------------------------------------------------

TEST(NveConstantTime, ParserFunctionAnnotation) {
  DiagnosticEngine diag;
  auto program = parse_source(
      "@constant_time\nint function main() { return 0; }\n"
      "int function plain() { return 0; }\n",
      diag);
  ASSERT_TRUE(!diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  const FunctionDecl* main_fn = find_function(*program, "main");
  ASSERT_TRUE(main_fn != nullptr);
  ASSERT_TRUE(main_fn->has_constant_time_annotation());
  ASSERT_TRUE(main_fn->constant_time_location().is_valid());
  const FunctionDecl* plain = find_function(*program, "plain");
  ASSERT_TRUE(plain != nullptr);
  ASSERT_FALSE(plain->has_constant_time_annotation());
  ASSERT_FALSE(program->has_constant_time_annotation());
}

TEST(NveConstantTime, ParserModuleAnnotation) {
  DiagnosticEngine diag;
  auto program = parse_source(
      "@constant_time\nmodule main;\nint function main() { return 0; }\n",
      diag);
  ASSERT_TRUE(!diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  ASSERT_TRUE(program->has_constant_time_annotation());
  ASSERT_TRUE(program->constant_time_location().is_valid());
}

TEST(NveConstantTime, ParserRejectsMalformedAnnotation) {
  DiagnosticEngine diag;
  auto program = parse_source(
      "@constant_time(\"x\")\nint function main() { return 0; }\n", diag);
  (void)program;
  ASSERT_TRUE(has_diagnostic_code(diag, "NRQ2021"));
}

// ---------------------------------------------------------------------------
// 3. ConstantTimeVerifier Tests
// ---------------------------------------------------------------------------

TEST(NveConstantTime, VerifierSkipsUnannotatedProgram) {
  VerifierRun run = run_verifier(R"(
int function main() {
    int i = secret.classify(2);
    if (i > 0) { return 1; }
    return 0;
}
)");
  ASSERT_TRUE(!run.diag.has_errors());
  ASSERT_EQ(run.findings, std::size_t{0});
  ASSERT_EQ(run.functions_analyzed, std::size_t{0});
}

TEST(NveConstantTime, VerifierDetectsSecretDependentBranch) {
  VerifierRun run = run_verifier(R"(
@constant_time
int function main() {
    int i = secret.classify(2);
    if (i > 0) { return 1; }
    return 0;
}
)");
  ASSERT_TRUE(run.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(run.diag, "NRQ3067"));
  ASSERT_TRUE(message_contains(run.diag, "secret-tainted condition"));
  ASSERT_TRUE(run.contradictions >= 1);
}

TEST(NveConstantTime, VerifierDetectsSecretDependentIndex) {
  VerifierRun run = run_verifier(R"(
@constant_time
int function main() {
    var int[4] values = [1, 2, 3, 4];
    int i = secret.classify(2);
    return values[i];
}
)");
  ASSERT_TRUE(run.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(run.diag, "NRQ3067"));
  ASSERT_TRUE(message_contains(run.diag, "secret-tainted index"));
}

TEST(NveConstantTime, VerifierDetectsSecretDependentLoopBound) {
  VerifierRun run = run_verifier(R"(
@constant_time
int function main() {
    int n = secret.classify(2);
    var int i = 0;
    while (i < n) {
        i = i + 1;
    }
    return i;
}
)");
  ASSERT_TRUE(run.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(run.diag, "NRQ3067"));
  ASSERT_TRUE(message_contains(run.diag, "secret-tainted"));
}

TEST(NveConstantTime, VerifierDetectsTimingSensitiveSink) {
  // Direct parser-only verifier: spell the qualified secret intrinsic
  // explicitly because module imports are resolved by the full pipeline.
  VerifierRun run = run_verifier(R"(
@constant_time
int function main() {
    int i = secret.classify(2);
    time.sleep_ms(i as int32);
    return 0;
}
)");
  ASSERT_TRUE(run.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(run.diag, "NRQ3067"));
  ASSERT_TRUE(message_contains(run.diag, "timing-sensitive"));
}

TEST(NveConstantTime, VerifierDetectsSecretDependentTimeoutDuration) {
  VerifierRun run = run_verifier(R"(
@constant_time
int function main() {
    int d = secret.classify(2);
    with_timeout(d + 1) {
        print("x");
    }
    return 0;
}
)");
  ASSERT_TRUE(run.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(run.diag, "NRQ3067"));
  ASSERT_TRUE(message_contains(run.diag, "secret-tainted duration"));
}

TEST(NveConstantTime, VerifierAllowsSecretIndependentArithmetic) {
  VerifierRun run = run_verifier(R"(
@constant_time
int function main() {
    int a = secret.classify(2);
    int b = a * 3 + 1;
    int c = b - a;
    return c;
}
)");
  ASSERT_FALSE(run.diag.has_errors());
  ASSERT_FALSE(has_diagnostic_code(run.diag, "NRQ3067"));
  ASSERT_FALSE(has_diagnostic_code(run.diag, "NRQ4115"));
  ASSERT_EQ(run.findings, std::size_t{0});
  ASSERT_EQ(run.timing_risks, std::size_t{0});
}

TEST(NveConstantTime, VerifierDeclassifyClearsTaint) {
  VerifierRun run = run_verifier(R"(
@constant_time
int function main() {
    int i = secret.classify(2);
    int p = secret.declassify(i);
    if (p > 0) { return 1; }
    return 0;
}
)");
  ASSERT_FALSE(run.diag.has_errors());
  ASSERT_FALSE(has_diagnostic_code(run.diag, "NRQ3067"));
  ASSERT_FALSE(has_diagnostic_code(run.diag, "NRQ4115"));
}

TEST(NveConstantTime, VerifierInterproceduralSecretBranch) {
  VerifierRun run = run_verifier(R"(
int function branchy(int x) {
    if (x > 0) { return 1; }
    return 0;
}
@constant_time
int function main() {
    int i = secret.classify(2);
    return branchy(i);
}
)");
  ASSERT_TRUE(run.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(run.diag, "NRQ3067"));
  ASSERT_TRUE(run.contradictions >= 1);
}

TEST(NveConstantTime, VerifierAllowsPublicCallIntoHelper) {
  VerifierRun run = run_verifier(R"(
int function add_one(int x) {
    if (x > 100) { return 0; }
    return x + 1;
}
@constant_time
int function main() {
    int n = add_one(3);
    return n * 2;
}
)");
  ASSERT_FALSE(run.diag.has_errors());
  ASSERT_FALSE(has_diagnostic_code(run.diag, "NRQ3067"));
  ASSERT_FALSE(has_diagnostic_code(run.diag, "NRQ4115"));
}

TEST(NveConstantTime, VerifierUnknownCallWithSecretUnprovenThenEnforce) {
  const char* code = R"(
@constant_time
int function main() {
    int i = secret.classify(2);
    print(i);
    return 0;
}
)";
  VerifierRun advisory = run_verifier(code);
  ASSERT_FALSE(advisory.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(advisory.diag, "NRQ4115"));
  ASSERT_TRUE(
      message_contains(advisory.diag, "unmodeled or external function"));
  ASSERT_TRUE(advisory.advisories >= 1);

  VerifierRun enforce = run_verifier(code, nve::NvePolicyMode::Enforce);
  ASSERT_TRUE(enforce.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(enforce.diag, "NRQ3067"));
  ASSERT_FALSE(has_diagnostic_code(enforce.diag, "NRQ4115"));
}

TEST(NveConstantTime, VerifierVariableLatencyDivisionUnprovenThenEnforce) {
  const char* code = R"(
@constant_time
int function main() {
    int i = secret.classify(2);
    int q = 100 / i;
    return q;
}
)";
  VerifierRun advisory = run_verifier(code);
  ASSERT_FALSE(advisory.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(advisory.diag, "NRQ4115"));
  ASSERT_TRUE(message_contains(advisory.diag, "variable-latency"));

  VerifierRun enforce = run_verifier(code, nve::NvePolicyMode::Enforce);
  ASSERT_TRUE(enforce.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(enforce.diag, "NRQ3067"));
}

TEST(NveConstantTime, VerifierRecursionUnproven) {
  const char* code = R"(
@constant_time
int function rec(int x) {
    if (x <= 0) { return 0; }
    return rec(x - 1);
}
int function main() { return rec(3); }
)";
  VerifierRun advisory = run_verifier(code);
  ASSERT_FALSE(advisory.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(advisory.diag, "NRQ4115"));
  ASSERT_TRUE(message_contains(advisory.diag, "recursive call"));

  VerifierRun enforce = run_verifier(code, nve::NvePolicyMode::Enforce);
  ASSERT_TRUE(enforce.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(enforce.diag, "NRQ3067"));
}

TEST(NveConstantTime, VerifierAsyncFactoryUnprovenThenEnforce) {
  const char* code = R"(
@constant_time
async int function spin() {
    return 0;
}

int function main() {
    return 0;
}
)";
  VerifierRun advisory = run_verifier(code);
  ASSERT_FALSE(advisory.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(advisory.diag, "NRQ4115"));
  ASSERT_TRUE(message_contains(advisory.diag, "async function 'spin'"));

  VerifierRun enforce = run_verifier(code, nve::NvePolicyMode::Enforce);
  ASSERT_TRUE(enforce.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(enforce.diag, "NRQ3067"));
}

TEST(NveConstantTime, VerifierAsyncCallWithSecretUnproven) {
  VerifierRun run = run_verifier(R"(
async int function spin(int x) {
    return x;
}

@constant_time
int function main() {
    int i = secret.classify(2);
    return spin(i);
}
)");
  ASSERT_FALSE(run.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(run.diag, "NRQ4115"));
  ASSERT_TRUE(message_contains(run.diag, "async function 'spin'"));
}

TEST(NveConstantTime, VerifierModuleAnnotationApplies) {
  VerifierRun run = run_verifier(R"(
@constant_time
module main;

int function main() {
    int i = secret.classify(2);
    if (i > 0) { return 1; }
    return 0;
}
)");
  ASSERT_TRUE(run.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(run.diag, "NRQ3067"));
}
