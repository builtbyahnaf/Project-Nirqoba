// NVE Phase 11 (1.221-beta) progress, termination, liveness and timing unit
// tests:
//   - NRQ3066 / NRQ4114 diagnostic catalog entries
//   - Parser metadata and validation for @terminates and @liveness
//   - ProgressVerifier: bounded/unbounded loops, finite recursion measures,
//     mutual recursion, infinite loops, exec budgets, deadlines, dynamic
//     delays, timed/untimed waits, liveness obligations, async state machines.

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
#include "nirqoba/NVE/Policy.h"
#include "nirqoba/NVE/ProgressVerifier.h"

using namespace nirq;

namespace {

std::unique_ptr<Program> parse_source(const std::string& code,
                                      DiagnosticEngine& diag) {
  SourceFile source("nve_progress_unit.nrqba", code);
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
  std::size_t termination_proven = 0;
  std::size_t liveness_proven = 0;
  std::size_t timing_violations = 0;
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

  nve::ProgressVerifier verifier(out.diag, std::move(sym_decls),
                                 std::move(decl_syms));
  nve::NvePolicy policy;
  policy.mode = mode;
  verifier.set_policy(policy);

  out.findings = verifier.run({out.program.get()});
  out.functions_analyzed = verifier.functions_analyzed();
  out.contradictions = verifier.contradictions_reported();
  out.advisories = verifier.advisories_reported();
  out.termination_proven = verifier.termination_proven();
  out.liveness_proven = verifier.liveness_obligations_proven();
  out.timing_violations = verifier.timing_violations();
  return out;
}

}  // namespace

// ---------------------------------------------------------------------------
// 1. Advisory Catalog Entry
// ---------------------------------------------------------------------------

TEST(NveProgress, AdvisoryCatalogEntry) {
  ASSERT_EQ(std::string(diag::kProgressViolation), std::string("NRQ3066"));
  const WarningDescriptor* descriptor =
      find_warning_descriptor(diag::kSecurityAdvisoryProgress);
  ASSERT_TRUE(descriptor != nullptr);
  ASSERT_EQ(std::string(descriptor->code), std::string("NRQ4114"));
  ASSERT_TRUE(descriptor->security);
  ASSERT_TRUE(descriptor->level == WarningLevel::High);
  ASSERT_TRUE(!descriptor->summary.empty());
}

// ---------------------------------------------------------------------------
// 2. Parser Tests
// ---------------------------------------------------------------------------

TEST(NveProgress, ParserTerminatesFunctionAndModule) {
  DiagnosticEngine diag;
  auto program = parse_source(
      "@terminates\nint function f() { return 0; }\n"
      "int function plain() { return 0; }\n",
      diag);
  ASSERT_TRUE(!diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  const FunctionDecl* f = find_function(*program, "f");
  ASSERT_TRUE(f != nullptr);
  ASSERT_TRUE(f->has_terminates_annotation());
  ASSERT_TRUE(f->terminates_location().is_valid());
  const FunctionDecl* plain = find_function(*program, "plain");
  ASSERT_TRUE(plain != nullptr);
  ASSERT_FALSE(plain->has_terminates_annotation());

  DiagnosticEngine module_diag;
  auto module_program = parse_source(
      "@terminates\nmodule main;\nint function main() { return 0; }\n",
      module_diag);
  ASSERT_TRUE(!module_diag.has_errors());
  ASSERT_TRUE(module_program != nullptr);
  ASSERT_TRUE(module_program->has_terminates_annotation());
  ASSERT_TRUE(module_program->terminates_location().is_valid());
}

TEST(NveProgress, ParserLivenessFunction) {
  DiagnosticEngine diag;
  auto program = parse_source(
      "@liveness(\"ready\")\n@liveness(\"served\")\n"
      "int function main() { return 0; }\n",
      diag);
  ASSERT_TRUE(!diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  const FunctionDecl* main_fn = find_function(*program, "main");
  ASSERT_TRUE(main_fn != nullptr);
  ASSERT_TRUE(main_fn->has_liveness_annotation());
  ASSERT_EQ(main_fn->liveness_annotations().size(), std::size_t{2});
  ASSERT_EQ(main_fn->liveness_annotations()[0].property, std::string("ready"));
  ASSERT_EQ(main_fn->liveness_annotations()[1].property, std::string("served"));
  ASSERT_TRUE(main_fn->liveness_annotations()[0].location.is_valid());
}

TEST(NveProgress, ParserRejectsLivenessOnModule) {
  DiagnosticEngine diag;
  auto program = parse_source(
      "@liveness(\"ready\")\nmodule main;\nint function main() { return 0; }\n",
      diag);
  (void)program;
  ASSERT_TRUE(has_diagnostic_code(diag, "NRQ2002"));
}

TEST(NveProgress, ParserRejectsEmptyLivenessProperty) {
  DiagnosticEngine diag;
  auto program = parse_source(
      "@liveness(\"\")\nint function main() { return 0; }\n", diag);
  (void)program;
  ASSERT_TRUE(has_diagnostic_code(diag, "NRQ2021"));
}

TEST(NveProgress, ParserRejectsMalformedTerminates) {
  DiagnosticEngine diag;
  auto program = parse_source(
      "@terminates(1)\nint function main() { return 0; }\n", diag);
  (void)program;
  ASSERT_TRUE(has_diagnostic_code(diag, "NRQ2021"));
}

// ---------------------------------------------------------------------------
// 3. ProgressVerifier Tests
// ---------------------------------------------------------------------------

TEST(NveProgress, VerifierSkipsUnannotatedProgram) {
  VerifierRun run = run_verifier(
      "int function main() {\n"
      "    while (true) { }\n"
      "    return 0;\n"
      "}\n");
  ASSERT_TRUE(!run.diag.has_errors());
  ASSERT_EQ(run.findings, std::size_t{0});
  ASSERT_EQ(run.functions_analyzed, std::size_t{0});
}

TEST(NveProgress, VerifierBoundedLoopProven) {
  VerifierRun run = run_verifier(R"(
@terminates
int function main() {
    var int i = 0;
    while (i < 10) {
        i = i + 1;
    }
    return i;
}
)");
  ASSERT_FALSE(has_diagnostic_code(run.diag, "NRQ3066"));
  ASSERT_FALSE(has_diagnostic_code(run.diag, "NRQ4114"));
  ASSERT_EQ(run.findings, std::size_t{0});
  ASSERT_EQ(run.termination_proven, std::size_t{1});
}

TEST(NveProgress, VerifierUnboundedLoopAdvisoryThenEnforce) {
  const char* code = R"(
@terminates
int function count(int n) {
    var int i = 0;
    while (i < n) {
        i = i + 1;
    }
    return i;
}
int function main() { return count(3); }
)";
  VerifierRun advisory = run_verifier(code);
  ASSERT_FALSE(advisory.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(advisory.diag, "NRQ4114"));
  ASSERT_TRUE(message_contains(advisory.diag, "unproven"));
  ASSERT_TRUE(advisory.advisories >= 1);

  VerifierRun enforce = run_verifier(code, nve::NvePolicyMode::Enforce);
  ASSERT_TRUE(enforce.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(enforce.diag, "NRQ3066"));
  ASSERT_FALSE(has_diagnostic_code(enforce.diag, "NRQ4114"));
}

TEST(NveProgress, VerifierDecreasingRecursionProven) {
  VerifierRun run = run_verifier(R"(
@terminates
int function f(int n) {
    if (n <= 0) { return 0; }
    return f(n - 1);
}
int function main() { return f(3); }
)");
  ASSERT_FALSE(has_diagnostic_code(run.diag, "NRQ3066"));
  ASSERT_FALSE(has_diagnostic_code(run.diag, "NRQ4114"));
  ASSERT_EQ(run.termination_proven, std::size_t{1});
}

TEST(NveProgress, VerifierMutualRecursionUnproven) {
  const char* code = R"(
@terminates
int function a(int n) {
    if (n <= 0) { return 0; }
    return b(n - 1);
}
int function b(int n) {
    if (n <= 0) { return 1; }
    return a(n - 1);
}
int function main() { return a(3); }
)";
  VerifierRun advisory = run_verifier(code);
  ASSERT_FALSE(advisory.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(advisory.diag, "NRQ4114"));
  ASSERT_TRUE(message_contains(advisory.diag, "mutually recursive"));

  VerifierRun enforce = run_verifier(code, nve::NvePolicyMode::Enforce);
  ASSERT_TRUE(enforce.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(enforce.diag, "NRQ3066"));
}

TEST(NveProgress, VerifierInfiniteLoopContradiction) {
  VerifierRun run = run_verifier(R"(
@terminates
int function spin() {
    while (true) { }
    return 0;
}
int function main() { return spin(); }
)");
  ASSERT_TRUE(run.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(run.diag, "NRQ3066"));
  ASSERT_EQ(run.contradictions, std::size_t{1});
  ASSERT_EQ(run.advisories, std::size_t{0});
}

TEST(NveProgress, VerifierExecBudgetExceeded) {
  VerifierRun run = run_verifier(R"(
@budget("exec", 2)
@terminates
int function main() {
    var int i = 0;
    while (i < 100) {
        i = i + 1;
    }
    return i;
}
)");
  ASSERT_TRUE(run.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(run.diag, "NRQ3066"));
  ASSERT_TRUE(message_contains(run.diag, "exceeding @budget"));
}

TEST(NveProgress, VerifierDeadlineExceeded) {
  VerifierRun run = run_verifier(R"(
@deadline(10)
int function main() {
    time.sleep_ms(50 as int32);
    return 0;
}
)");
  ASSERT_TRUE(run.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(run.diag, "NRQ3066"));
  ASSERT_TRUE(message_contains(run.diag, "exceeds @deadline"));
  ASSERT_EQ(run.timing_violations, std::size_t{1});
}

TEST(NveProgress, VerifierDynamicDeadlineUnprovenThenEnforce) {
  const char* code = R"(
int function nap(int ms) {
    time.sleep_ms(ms as int32);
    return 0;
}
@deadline(100)
int function main() {
    return nap(10);
}
)";
  VerifierRun advisory = run_verifier(code);
  ASSERT_FALSE(advisory.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(advisory.diag, "NRQ4114"));
  ASSERT_TRUE(message_contains(advisory.diag, "not a constant"));

  VerifierRun enforce = run_verifier(code, nve::NvePolicyMode::Enforce);
  ASSERT_TRUE(enforce.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(enforce.diag, "NRQ3066"));
}

TEST(NveProgress, VerifierTimedWaitWithinDeadlineProven) {
  VerifierRun run = run_verifier(R"(
@deadline(100)
int function main() {
    let ptr byte lock = mutex.create();
    if (mutex.lock_for(lock, 50)) {
        mutex.unlock(lock);
    }
    mutex.destroy(lock);
    return 0;
}
)");
  ASSERT_FALSE(has_diagnostic_code(run.diag, "NRQ3066"));
  ASSERT_FALSE(has_diagnostic_code(run.diag, "NRQ4114"));
}

TEST(NveProgress, VerifierLivenessUntimedWaitAdvisoryThenEnforce) {
  const char* code = R"(
@liveness("ready")
int function main() {
    let ptr byte m = mutex.create();
    mutex.lock(m);
    mutex.unlock(m);
    mutex.destroy(m);
    return 0;
}
)";
  VerifierRun advisory = run_verifier(code);
  ASSERT_FALSE(advisory.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(advisory.diag, "NRQ4114"));
  ASSERT_TRUE(message_contains(advisory.diag, "untimed blocking wait"));
  ASSERT_EQ(advisory.liveness_proven, std::size_t{0});

  VerifierRun enforce = run_verifier(code, nve::NvePolicyMode::Enforce);
  ASSERT_TRUE(enforce.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(enforce.diag, "NRQ3066"));
}

TEST(NveProgress, VerifierLivenessTimedWaitProven) {
  VerifierRun run = run_verifier(R"(
@liveness("ready")
int function main() {
    let ptr byte m = mutex.create();
    if (mutex.lock_for(m, 50)) {
        mutex.unlock(m);
    }
    mutex.destroy(m);
    return 0;
}
)");
  ASSERT_EQ(run.findings, std::size_t{0});
  ASSERT_EQ(run.liveness_proven, std::size_t{1});
}

TEST(NveProgress, VerifierLivenessWithinTimeoutRegionProven) {
  VerifierRun run = run_verifier(R"(
@liveness("ready")
int function main() {
    let ptr byte m = mutex.create();
    with_timeout(50) {
        mutex.lock(m);
        mutex.unlock(m);
    }
    mutex.destroy(m);
    return 0;
}
)");
  ASSERT_EQ(run.findings, std::size_t{0});
  ASSERT_EQ(run.liveness_proven, std::size_t{1});
}

TEST(NveProgress, VerifierAsyncTerminationUnprovenThenEnforce) {
  const char* code = R"(
@terminates
async int function spin() {
    var int i = 0;
    while (true) {
        i = i + 1;
    }
    return 0;
}

int function main() {
    return 0;
}
)";
  VerifierRun advisory = run_verifier(code);
  ASSERT_FALSE(advisory.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(advisory.diag, "NRQ4114"));
  ASSERT_TRUE(message_contains(advisory.diag, "async function 'spin'"));

  VerifierRun enforce = run_verifier(code, nve::NvePolicyMode::Enforce);
  ASSERT_TRUE(enforce.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(enforce.diag, "NRQ3066"));
}

TEST(NveProgress, VerifierAsyncDeadlineUnproven) {
  VerifierRun run = run_verifier(R"(
@deadline(100)
async int function nap() {
    return 0;
}

int function main() {
    return 0;
}
)");
  ASSERT_FALSE(run.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(run.diag, "NRQ4114"));
  ASSERT_TRUE(message_contains(run.diag, "async function 'nap'"));
}

TEST(NveProgress, VerifierLaunchSchedulingTimingUnproven) {
  VerifierRun run = run_verifier(R"(
async int function nap() {
    return 0;
}

@deadline(100)
int function main() {
    task_scope {
        Task<int> t = launch nap();
        int x = await t;
    }
    return 0;
}
)");
  ASSERT_FALSE(run.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(run.diag, "NRQ4114"));
  ASSERT_TRUE(message_contains(run.diag, "scheduling"));
}
