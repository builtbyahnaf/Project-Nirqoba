// NVE Phase 11 (1.221-beta) concurrency verification unit tests:
//   - NRQ3065 / NRQ4113 diagnostic catalog entries
//   - Parser metadata and validation for @concurrency
//   - ConcurrencyVerifier: async data races, atomics and memory orders,
//     modeled locks, lock-order cycles and @lock_order annotations, lock
//     imbalance policy, unmodeled spawn targets, async state machines.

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
#include "nirqoba/NVE/ConcurrencyVerifier.h"
#include "nirqoba/NVE/Policy.h"

using namespace nirq;

namespace {

std::unique_ptr<Program> parse_source(const std::string& code,
                                      DiagnosticEngine& diag) {
  SourceFile source("nve_concurrency_unit.nrqba", code);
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
  std::size_t races = 0;
  std::size_t lock_cycles = 0;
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

  nve::ConcurrencyVerifier verifier(out.diag, std::move(sym_decls),
                                    std::move(decl_syms));
  nve::NvePolicy policy;
  policy.mode = mode;
  verifier.set_policy(policy);

  out.findings = verifier.run({out.program.get()});
  out.functions_analyzed = verifier.functions_analyzed();
  out.contradictions = verifier.contradictions_reported();
  out.advisories = verifier.advisories_reported();
  out.races = verifier.races_detected();
  out.lock_cycles = verifier.lock_cycles_detected();
  return out;
}

const char* kAsyncRace = R"(
async int function bump(borrow mut ptr int p) {
    *p = *p + 1;
    return 0;
}

@concurrency
int function main() {
    var int counter = 0;
    task_scope {
        Task<int> a = launch bump(&counter);
        Task<int> b = launch bump(&counter);
        int x = await a;
        int y = await b;
    }
    return 0;
}
)";

const char* kAsyncAtomic = R"(
async int function bump(borrow mut int* p) {
    atomic.fetch_add(p, 1, 5);
    return 0;
}

@concurrency
int function main() {
    var int counter = 0;
    task_scope {
        Task<int> a = launch bump(&counter);
        Task<int> b = launch bump(&counter);
        int x = await a;
        int y = await b;
    }
    return 0;
}
)";

const char* kAsyncLocked = R"(
async int function bump(borrow mut int* p, ptr byte lock) {
    mutex.lock(lock);
    *p = *p + 1;
    mutex.unlock(lock);
    return 0;
}

@concurrency
int function main() {
    let ptr byte lock = mutex.create();
    var int counter = 0;
    task_scope {
        Task<int> a = launch bump(&counter, lock);
        Task<int> b = launch bump(&counter, lock);
        int x = await a;
        int y = await b;
    }
    mutex.destroy(lock);
    return 0;
}
)";

const char* kThreadRace = R"(
void function worker(borrow mut ptr int p) {
    *p = *p + 1;
}

@concurrency
int function main() {
    var int counter = 0;
    let ptr byte w1 = thread.spawn(worker, &counter);
    let ptr byte w2 = thread.spawn(worker, &counter);
    thread.join(w1);
    thread.join(w2);
    return counter;
}
)";

const char* kThreadSequential = R"(
void function worker(borrow mut ptr int p) {
    *p = *p + 1;
}

@concurrency
int function main() {
    var int counter = 0;
    let ptr byte w1 = thread.spawn(worker, &counter);
    thread.join(w1);
    let ptr byte w2 = thread.spawn(worker, &counter);
    thread.join(w2);
    return counter;
}
)";

const char* kLockCycle = R"(
void function ab() {
    let a = mutex.create();
    let b = mutex.create();
    mutex.lock(a);
    mutex.lock(b);
    mutex.unlock(b);
    mutex.unlock(a);
    mutex.destroy(a);
    mutex.destroy(b);
}

void function ba() {
    let a = mutex.create();
    let b = mutex.create();
    mutex.lock(b);
    mutex.lock(a);
    mutex.unlock(a);
    mutex.unlock(b);
    mutex.destroy(a);
    mutex.destroy(b);
}

@concurrency
int function main() {
    ab();
    ba();
    return 0;
}
)";

const char* kLockOrderInversion = R"(
@lock_order("a", "b")
@concurrency
int function main() {
    let a = mutex.create();
    let b = mutex.create();
    mutex.lock(b);
    mutex.lock(a);
    mutex.unlock(a);
    mutex.unlock(b);
    mutex.destroy(a);
    mutex.destroy(b);
    return 0;
}
)";

const char* kLockOrderRespected = R"(
@lock_order("a", "b")
@concurrency
int function main() {
    let a = mutex.create();
    let b = mutex.create();
    mutex.lock(a);
    mutex.lock(b);
    mutex.unlock(b);
    mutex.unlock(a);
    mutex.destroy(a);
    mutex.destroy(b);
    return 0;
}
)";

const char* kLockImbalance = R"(
@concurrency
int function main() {
    let ptr byte lock = mutex.create();
    mutex.lock(lock);
    return 0;
}
)";

}  // namespace

// ---------------------------------------------------------------------------
// 1. Advisory Catalog Entries
// ---------------------------------------------------------------------------

TEST(NveConcurrency, AdvisoryCatalogEntry) {
  ASSERT_EQ(std::string(diag::kConcurrencyViolation), std::string("NRQ3065"));
  const WarningDescriptor* descriptor =
      find_warning_descriptor(diag::kSecurityAdvisoryConcurrency);
  ASSERT_TRUE(descriptor != nullptr);
  ASSERT_EQ(std::string(descriptor->code), std::string("NRQ4113"));
  ASSERT_TRUE(descriptor->security);
  ASSERT_TRUE(descriptor->level == WarningLevel::High);
  ASSERT_TRUE(!descriptor->summary.empty());
}

// ---------------------------------------------------------------------------
// 2. Parser Tests
// ---------------------------------------------------------------------------

TEST(NveConcurrency, ParserFunctionAnnotation) {
  DiagnosticEngine diag;
  auto program = parse_source(
      "@concurrency\nint function main() { return 0; }\n"
      "int function plain() { return 0; }\n",
      diag);
  ASSERT_TRUE(!diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  const FunctionDecl* main_fn = find_function(*program, "main");
  ASSERT_TRUE(main_fn != nullptr);
  ASSERT_TRUE(main_fn->has_concurrency_annotation());
  ASSERT_TRUE(main_fn->concurrency_location().is_valid());
  const FunctionDecl* plain = find_function(*program, "plain");
  ASSERT_TRUE(plain != nullptr);
  ASSERT_FALSE(plain->has_concurrency_annotation());
  ASSERT_FALSE(program->has_concurrency_annotation());
}

TEST(NveConcurrency, ParserModuleAnnotation) {
  DiagnosticEngine diag;
  auto program = parse_source(
      "@concurrency\nmodule main;\nint function main() { return 0; }\n",
      diag);
  ASSERT_TRUE(!diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  ASSERT_TRUE(program->has_concurrency_annotation());
  ASSERT_TRUE(program->concurrency_location().is_valid());
}

TEST(NveConcurrency, ParserRejectsMalformedAnnotation) {
  DiagnosticEngine diag;
  auto program = parse_source(
      "@concurrency(1)\nint function main() { return 0; }\n", diag);
  (void)program;
  ASSERT_TRUE(has_diagnostic_code(diag, "NRQ2021"));
}

// ---------------------------------------------------------------------------
// 3. ConcurrencyVerifier Tests
// ---------------------------------------------------------------------------

TEST(NveConcurrency, VerifierSkipsUnannotatedProgram) {
  std::string code = kAsyncRace;
  const std::string needle = "@concurrency\n";
  const std::size_t pos = code.find(needle);
  ASSERT_TRUE(pos != std::string::npos);
  code.erase(pos, needle.size());
  VerifierRun run = run_verifier(code);
  ASSERT_TRUE(!run.diag.has_errors());
  ASSERT_EQ(run.findings, std::size_t{0});
  ASSERT_EQ(run.functions_analyzed, std::size_t{0});
  ASSERT_EQ(run.races, std::size_t{0});
}

TEST(NveConcurrency, VerifierDetectsAsyncDataRace) {
  VerifierRun run = run_verifier(kAsyncRace);
  ASSERT_TRUE(has_diagnostic_code(run.diag, "NRQ3065"));
  ASSERT_TRUE(message_contains(run.diag, "data race"));
  ASSERT_TRUE(run.races >= 1);
  ASSERT_TRUE(run.contradictions >= 1);
  ASSERT_EQ(run.findings, run.contradictions + run.advisories);
}

TEST(NveConcurrency, VerifierAtomicAccessIsRaceFree) {
  VerifierRun run = run_verifier(kAsyncAtomic);
  ASSERT_TRUE(!run.diag.has_errors());
  ASSERT_FALSE(has_diagnostic_code(run.diag, "NRQ3065"));
  ASSERT_FALSE(has_diagnostic_code(run.diag, "NRQ4113"));
  ASSERT_EQ(run.races, std::size_t{0});
}

TEST(NveConcurrency, VerifierLockProtectedAsyncIsRaceFree) {
  VerifierRun run = run_verifier(kAsyncLocked);
  ASSERT_FALSE(has_diagnostic_code(run.diag, "NRQ3065"));
  ASSERT_FALSE(has_diagnostic_code(run.diag, "NRQ4113"));
  ASSERT_EQ(run.races, std::size_t{0});
}

TEST(NveConcurrency, VerifierDetectsThreadSpawnRace) {
  VerifierRun run = run_verifier(kThreadRace);
  ASSERT_TRUE(has_diagnostic_code(run.diag, "NRQ3065"));
  ASSERT_TRUE(message_contains(run.diag, "data race"));
  ASSERT_TRUE(run.races >= 1);
}

TEST(NveConcurrency, VerifierSequentialSpawnsJoinBeforeNext) {
  VerifierRun run = run_verifier(kThreadSequential);
  ASSERT_FALSE(has_diagnostic_code(run.diag, "NRQ3065"));
  ASSERT_EQ(run.races, std::size_t{0});
}

TEST(NveConcurrency, VerifierDetectsLockOrderCycle) {
  VerifierRun run = run_verifier(kLockCycle);
  ASSERT_TRUE(has_diagnostic_code(run.diag, "NRQ3065"));
  ASSERT_TRUE(message_contains(run.diag, "lock-order cycle"));
  ASSERT_TRUE(run.lock_cycles >= 1);
}

TEST(NveConcurrency, VerifierLockOrderAnnotationInversion) {
  VerifierRun run = run_verifier(kLockOrderInversion);
  ASSERT_TRUE(has_diagnostic_code(run.diag, "NRQ3065"));
  ASSERT_TRUE(run.lock_cycles >= 1);
}

TEST(NveConcurrency, VerifierLockOrderAnnotationRespected) {
  VerifierRun run = run_verifier(kLockOrderRespected);
  ASSERT_FALSE(has_diagnostic_code(run.diag, "NRQ3065"));
  ASSERT_EQ(run.lock_cycles, std::size_t{0});
}

TEST(NveConcurrency, VerifierLockImbalanceAdvisoryThenEnforce) {
  VerifierRun advisory = run_verifier(kLockImbalance);
  ASSERT_FALSE(advisory.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(advisory.diag, "NRQ4113"));
  ASSERT_TRUE(message_contains(advisory.diag, "still held"));
  ASSERT_TRUE(advisory.advisories >= 1);

  VerifierRun enforce =
      run_verifier(kLockImbalance, nve::NvePolicyMode::Enforce);
  ASSERT_TRUE(enforce.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(enforce.diag, "NRQ3065"));
  ASSERT_FALSE(has_diagnostic_code(enforce.diag, "NRQ4113"));
}

TEST(NveConcurrency, VerifierRejectsInvalidConstantMemoryOrder) {
  VerifierRun run = run_verifier(R"(
@concurrency
int function main() {
    var int x = 0;
    atomic.fetch_add(&x, 1, 9);
    return x;
}
)");
  ASSERT_TRUE(has_diagnostic_code(run.diag, "NRQ3065"));
  ASSERT_TRUE(message_contains(run.diag, "invalid constant memory order"));
}

TEST(NveConcurrency, VerifierRejectsInvalidCompareExchangeFailureOrder) {
  VerifierRun run = run_verifier(R"(
@concurrency
int function main() {
    var int x = 0;
    atomic.compare_exchange(&x, 1, 2, 3, 4);
    return x;
}
)");
  ASSERT_TRUE(has_diagnostic_code(run.diag, "NRQ3065"));
  ASSERT_TRUE(
      message_contains(run.diag, "invalid compare_exchange failure memory order"));
}

TEST(NveConcurrency, VerifierNonConstantMemoryOrderUnproven) {
  const char* code = R"(
@concurrency
int function main() {
    var int x = 0;
    int order = 2;
    return atomic.load(&x, order);
}
)";
  VerifierRun advisory = run_verifier(code);
  ASSERT_FALSE(advisory.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(advisory.diag, "NRQ4113"));
  ASSERT_TRUE(message_contains(advisory.diag, "non-constant memory order"));

  VerifierRun enforce = run_verifier(code, nve::NvePolicyMode::Enforce);
  ASSERT_TRUE(enforce.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(enforce.diag, "NRQ3065"));
}

TEST(NveConcurrency, VerifierUnsupportedAtomicOperationAdvisory) {
  VerifierRun run = run_verifier(R"(
@concurrency
int function main() {
    var int x = 0;
    atomic.frobnicate(&x, 1);
    return x;
}
)");
  ASSERT_FALSE(run.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(run.diag, "NRQ4113"));
  ASSERT_TRUE(message_contains(run.diag, "unsupported atomic operation"));
}

TEST(NveConcurrency, VerifierUnmodeledSpawnTargetAdvisoryThenEnforce) {
  const char* code = R"(
@concurrency
int function main() {
    let ptr byte w = thread.spawn(callback);
    thread.join(w);
    return 0;
}
)";
  VerifierRun advisory = run_verifier(code);
  ASSERT_FALSE(advisory.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(advisory.diag, "NRQ4113"));
  ASSERT_TRUE(message_contains(advisory.diag, "thread.spawn target"));

  VerifierRun enforce = run_verifier(code, nve::NvePolicyMode::Enforce);
  ASSERT_TRUE(enforce.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(enforce.diag, "NRQ3065"));
}

TEST(NveConcurrency, VerifierModuleAnnotationApplies) {
  VerifierRun run = run_verifier(R"(
@concurrency
module main;

async int function bump(borrow mut ptr int p) {
    *p = *p + 1;
    return 0;
}

int function main() {
    var int counter = 0;
    task_scope {
        Task<int> a = launch bump(&counter);
        Task<int> b = launch bump(&counter);
        int x = await a;
        int y = await b;
    }
    return 0;
}
)");
  ASSERT_TRUE(has_diagnostic_code(run.diag, "NRQ3065"));
  ASSERT_TRUE(run.races >= 1);
}
