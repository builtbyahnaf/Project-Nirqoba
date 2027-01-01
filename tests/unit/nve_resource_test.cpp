// NVE Phase 8.4 (1.207-beta) resource guarantees unit tests:
//   - NRQ3064 / NRQ4112 advisory catalog entry
//   - Parser metadata and validation for @budget, @deadline, @lock_order
//   - ResourceGuaranteesVerifier static checks (module ceilings, deadlines,
//     direct/mutual recursion, unbounded loops, lock ordering, stack usage)
//   - Runtime ABI helpers in nirqoba/runtime/nve.h

#include "test_harness.h"

#include <cstdint>
#include <limits>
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
#include "nirqoba/NVE/ResourceGuarantees.h"
#include "nirqoba/runtime/nve.h"

using namespace nirq;

namespace {

std::unique_ptr<Program> parse_source(const std::string& code,
                                      DiagnosticEngine& diag) {
  SourceFile source("nve_resource_unit.nrqba", code);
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

std::size_t count_diagnostic_code(const DiagnosticEngine& diag,
                                  const std::string& code) {
  std::size_t count = 0;
  for (const Diagnostic& diagnostic : diag.diagnostics()) {
    if (diagnostic.code == code) ++count;
  }
  return count;
}

struct VerifierRun {
  DiagnosticEngine diag;
  std::unique_ptr<Program> program;
  std::size_t findings = 0;
  std::size_t functions_analyzed = 0;
  std::size_t contradictions_reported = 0;
  std::size_t advisories_reported = 0;
  std::size_t recursion_cycles_found = 0;
  std::size_t lock_violations_found = 0;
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

  nve::ResourceGuaranteesVerifier verifier(out.diag, std::move(sym_decls),
                                           std::move(decl_syms));
  nve::NvePolicy policy;
  policy.mode = mode;
  verifier.set_policy(policy);

  out.findings = verifier.run({out.program.get()});
  out.functions_analyzed = verifier.functions_analyzed();
  out.contradictions_reported = verifier.contradictions_reported();
  out.advisories_reported = verifier.advisories_reported();
  out.recursion_cycles_found = verifier.recursion_cycles_found();
  out.lock_violations_found = verifier.lock_violations_found();
  return out;
}

}  // namespace

// ---------------------------------------------------------------------------
// 1. Advisory Catalog Entry
// ---------------------------------------------------------------------------

TEST(NveResource, AdvisoryCatalogEntry) {
  ASSERT_EQ(std::string(diag::kResourceViolation), std::string("NRQ3064"));
  const WarningDescriptor* descriptor =
      find_warning_descriptor(diag::kSecurityAdvisoryResourceGuarantee);
  ASSERT_TRUE(descriptor != nullptr);
  ASSERT_EQ(std::string(descriptor->code), std::string("NRQ4112"));
  ASSERT_TRUE(descriptor->security);
  ASSERT_TRUE(descriptor->level == WarningLevel::High);
  ASSERT_TRUE(!descriptor->summary.empty());
}

// ---------------------------------------------------------------------------
// 2. Parser Tests
// ---------------------------------------------------------------------------

TEST(NveResource, ParserModuleLevelAnnotations) {
  DiagnosticEngine diag;
  auto program = parse_source(
      "@budget(\"alloc\", 1024)\n"
      "@budget(\"heap\", 2048)\n"
      "@budget(\"stack\", 512)\n"
      "@budget(\"exec\", 1000)\n"
      "@budget(\"recursion\", 8)\n"
      "@deadline(500)\n"
      "@lock_order(\"a\", \"b\", \"c\")\n"
      "module main;\n"
      "int function main() { return 0; }\n",
      diag);
  ASSERT_TRUE(!diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  ASSERT_TRUE(program->has_resource_annotation());
  ASSERT_EQ(program->resource_budgets().size(), std::size_t{5});
  ASSERT_EQ(program->resource_budgets()[0].kind, std::string("alloc"));
  ASSERT_EQ(program->resource_budgets()[0].limit, std::uint64_t{1024});
  ASSERT_EQ(program->resource_budgets()[1].kind, std::string("heap"));
  ASSERT_EQ(program->resource_budgets()[1].limit, std::uint64_t{2048});
  ASSERT_EQ(program->resource_budgets()[2].kind, std::string("stack"));
  ASSERT_EQ(program->resource_budgets()[2].limit, std::uint64_t{512});
  ASSERT_EQ(program->resource_budgets()[3].kind, std::string("exec"));
  ASSERT_EQ(program->resource_budgets()[3].limit, std::uint64_t{1000});
  ASSERT_EQ(program->resource_budgets()[4].kind, std::string("recursion"));
  ASSERT_EQ(program->resource_budgets()[4].limit, std::uint64_t{8});

  ASSERT_TRUE(program->has_deadline_annotation());
  ASSERT_EQ(program->deadline_annotation().budget_ms, std::uint64_t{500});
  ASSERT_TRUE(program->deadline_annotation().location.is_valid());

  ASSERT_TRUE(program->has_lock_order_annotation());
  ASSERT_EQ(program->lock_orders().size(), std::size_t{1});
  ASSERT_EQ(program->lock_orders()[0].locks.size(), std::size_t{3});
  ASSERT_EQ(program->lock_orders()[0].locks[0], std::string("a"));
  ASSERT_EQ(program->lock_orders()[0].locks[1], std::string("b"));
  ASSERT_EQ(program->lock_orders()[0].locks[2], std::string("c"));
}

TEST(NveResource, ParserFunctionAnnotationsComposeWithCapability) {
  DiagnosticEngine diag;
  auto program = parse_source(
      "@capability(\"db.access\")\n"
      "@budget(\"alloc\", 4096)\n"
      "module main;\n"
      "\n"
      "@requires(\"db.access\")\n"
      "@budget(\"alloc\", 512)\n"
      "@deadline(250)\n"
      "@lock_order(\"alpha\", \"beta\")\n"
      "int function work() { return 0; }\n"
      "\n"
      "int function main() { return work(); }\n",
      diag);
  ASSERT_TRUE(!diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  ASSERT_TRUE(program->has_capability_annotation());
  ASSERT_TRUE(program->has_resource_annotation());

  const FunctionDecl* work = find_function(*program, "work");
  ASSERT_TRUE(work != nullptr);
  ASSERT_TRUE(work->has_requires_annotation());
  ASSERT_TRUE(work->has_resource_annotation());
  ASSERT_EQ(work->resource_budgets().size(), std::size_t{1});
  ASSERT_EQ(work->resource_budgets()[0].kind, std::string("alloc"));
  ASSERT_EQ(work->resource_budgets()[0].limit, std::uint64_t{512});
  ASSERT_TRUE(work->has_deadline_annotation());
  ASSERT_EQ(work->deadline_annotation().budget_ms, std::uint64_t{250});
  ASSERT_EQ(work->lock_orders().size(), std::size_t{1});
  ASSERT_EQ(work->lock_orders()[0].locks.size(), std::size_t{2});
}

TEST(NveResource, ParserRejectsMalformedBudget) {
  // Unknown kind
  {
    DiagnosticEngine diag;
    parse_source(
        "@budget(\"gpu\", 100)\n"
        "module main;\n"
        "int function main() { return 0; }\n",
        diag);
    ASSERT_TRUE(diag.has_errors());
  }
  // Missing argument
  {
    DiagnosticEngine diag;
    parse_source(
        "@budget(\"alloc\")\n"
        "module main;\n"
        "int function main() { return 0; }\n",
        diag);
    ASSERT_TRUE(diag.has_errors());
  }
  // Extra argument
  {
    DiagnosticEngine diag;
    parse_source(
        "@budget(\"alloc\", 64, 128)\n"
        "module main;\n"
        "int function main() { return 0; }\n",
        diag);
    ASSERT_TRUE(diag.has_errors());
  }
  // Negative limit
  {
    DiagnosticEngine diag;
    parse_source(
        "@budget(\"alloc\", -1)\n"
        "module main;\n"
        "int function main() { return 0; }\n",
        diag);
    ASSERT_TRUE(diag.has_errors());
  }
  // Non-integer limit
  {
    DiagnosticEngine diag;
    parse_source(
        "@budget(\"alloc\", \"big\")\n"
        "module main;\n"
        "int function main() { return 0; }\n",
        diag);
    ASSERT_TRUE(diag.has_errors());
  }
  // Overflow literal
  {
    DiagnosticEngine diag;
    parse_source(
        "@budget(\"alloc\", 999999999999999999999999999999)\n"
        "module main;\n"
        "int function main() { return 0; }\n",
        diag);
    ASSERT_TRUE(diag.has_errors());
  }
}

TEST(NveResource, ParserRejectsMalformedDeadline) {
  // Missing argument
  {
    DiagnosticEngine diag;
    parse_source(
        "@deadline()\n"
        "module main;\n"
        "int function main() { return 0; }\n",
        diag);
    ASSERT_TRUE(diag.has_errors());
  }
  // Negative deadline
  {
    DiagnosticEngine diag;
    parse_source(
        "@deadline(-10)\n"
        "module main;\n"
        "int function main() { return 0; }\n",
        diag);
    ASSERT_TRUE(diag.has_errors());
  }
  // Overflow literal
  {
    DiagnosticEngine diag;
    parse_source(
        "@deadline(999999999999999999999999999999)\n"
        "module main;\n"
        "int function main() { return 0; }\n",
        diag);
    ASSERT_TRUE(diag.has_errors());
  }
}

TEST(NveResource, ParserRejectsMalformedLockOrder) {
  // Fewer than 2 locks
  {
    DiagnosticEngine diag;
    parse_source(
        "@lock_order(\"only\")\n"
        "module main;\n"
        "int function main() { return 0; }\n",
        diag);
    ASSERT_TRUE(diag.has_errors());
  }
  // Duplicate lock name
  {
    DiagnosticEngine diag;
    parse_source(
        "@lock_order(\"a\", \"b\", \"a\")\n"
        "module main;\n"
        "int function main() { return 0; }\n",
        diag);
    ASSERT_TRUE(diag.has_errors());
  }
  // Non-string argument
  {
    DiagnosticEngine diag;
    parse_source(
        "@lock_order(\"a\", 42)\n"
        "module main;\n"
        "int function main() { return 0; }\n",
        diag);
    ASSERT_TRUE(diag.has_errors());
  }
}

TEST(NveResource, ParserUnannotatedHasNoResourceAnnotation) {
  DiagnosticEngine diag;
  auto program = parse_source(
      "module main;\n"
      "int function helper() { return 1; }\n"
      "int function main() { return helper(); }\n",
      diag);
  ASSERT_TRUE(!diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  ASSERT_TRUE(!program->has_resource_annotation());
  ASSERT_TRUE(!program->has_deadline_annotation());
  ASSERT_TRUE(!program->has_lock_order_annotation());
  const FunctionDecl* main_fn = find_function(*program, "main");
  ASSERT_TRUE(main_fn != nullptr);
  ASSERT_TRUE(!main_fn->has_resource_annotation());
}

// ---------------------------------------------------------------------------
// 3. ResourceGuaranteesVerifier Tests
// ---------------------------------------------------------------------------

TEST(NveResource, VerifierSkipsUnannotatedProgram) {
  VerifierRun run = run_verifier(
      "module main;\n"
      "int function main() { return 0; }\n");
  ASSERT_TRUE(!run.diag.has_errors());
  ASSERT_EQ(run.diag.diagnostics().size(), std::size_t{0});
  ASSERT_EQ(run.functions_analyzed, std::size_t{0});
  ASSERT_EQ(run.findings, std::size_t{0});
}

TEST(NveResource, VerifierFunctionBudgetExceedsModuleCeiling) {
  VerifierRun run = run_verifier(
      "@budget(\"alloc\", 256)\n"
      "module main;\n"
      "@budget(\"alloc\", 512)\n"
      "int function main() { return 0; }\n");
  ASSERT_TRUE(run.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(run.diag, diag::kResourceViolation));
  ASSERT_TRUE(message_contains(run.diag, "exceeds module ceiling"));
}

TEST(NveResource, VerifierFunctionDeadlineExceedsModuleCeiling) {
  VerifierRun run = run_verifier(
      "@deadline(100)\n"
      "module main;\n"
      "@deadline(250)\n"
      "int function main() { return 0; }\n");
  ASSERT_TRUE(run.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(run.diag, diag::kResourceViolation));
  ASSERT_TRUE(message_contains(run.diag, "exceeds module deadline ceiling"));
}

TEST(NveResource, VerifierCallerDeadlineTighterThanCallee) {
  VerifierRun run = run_verifier(
      "module main;\n"
      "@deadline(500)\n"
      "int function slow() { return 0; }\n"
      "@deadline(100)\n"
      "int function main() { return slow(); }\n");
  ASSERT_TRUE(run.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(run.diag, diag::kResourceViolation));
  ASSERT_TRUE(message_contains(run.diag, "looser @deadline"));
}

TEST(NveResource, VerifierDirectRecursionWithZeroBudget) {
  VerifierRun run = run_verifier(
      "module main;\n"
      "@budget(\"recursion\", 0)\n"
      "int function boom(int n) {\n"
      "  if (n <= 0) { return 0; }\n"
      "  return boom(n - 1);\n"
      "}\n"
      "int function main() { return boom(1); }\n");
  ASSERT_TRUE(run.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(run.diag, diag::kResourceViolation));
  ASSERT_TRUE(run.recursion_cycles_found >= 1u);
}

TEST(NveResource, VerifierMutualRecursionAdvisoryAndEnforce) {
  const std::string source =
      "@budget(\"exec\", 1000)\n"
      "module main;\n"
      "int function b(int n) {\n"
      "  if (n <= 0) { return 0; }\n"
      "  return a(n - 1);\n"
      "}\n"
      "int function a(int n) {\n"
      "  if (n <= 0) { return 0; }\n"
      "  return b(n - 1);\n"
      "}\n"
      "int function main() { return a(2); }\n";

  // Default advisory mode -> NRQ4112, no hard error.
  VerifierRun adv = run_verifier(source, nve::NvePolicyMode::Advisory);
  ASSERT_TRUE(!adv.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(adv.diag,
                                  diag::kSecurityAdvisoryResourceGuarantee));
  ASSERT_TRUE(adv.recursion_cycles_found >= 1u);
  ASSERT_TRUE(adv.advisories_reported >= 1u);

  // Enforce mode -> NRQ3064 error.
  VerifierRun enf = run_verifier(source, nve::NvePolicyMode::Enforce);
  ASSERT_TRUE(enf.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(enf.diag, diag::kResourceViolation));
  ASSERT_TRUE(enf.recursion_cycles_found >= 1u);
  ASSERT_TRUE(enf.contradictions_reported >= 1u);
}

TEST(NveResource, VerifierUnboundedLoopUnderExecBudget) {
  const std::string source =
      "module main;\n"
      "@budget(\"exec\", 100)\n"
      "int function main() {\n"
      "  int i = 0;\n"
      "  while (i < 10) {\n"
      "    i = i + 1;\n"
      "  }\n"
      "  return i;\n"
      "}\n";

  VerifierRun adv = run_verifier(source, nve::NvePolicyMode::Advisory);
  ASSERT_TRUE(!adv.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(adv.diag,
                                  diag::kSecurityAdvisoryResourceGuarantee));
  ASSERT_TRUE(message_contains(adv.diag, "unproven iteration bound"));

  VerifierRun enf = run_verifier(source, nve::NvePolicyMode::Enforce);
  ASSERT_TRUE(enf.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(enf.diag, diag::kResourceViolation));
}

TEST(NveResource, VerifierLockOrderInversion) {
  VerifierRun run = run_verifier(
      "module main;\n"
      "void function lock_acquire(string name) {}\n"
      "void function lock_release(string name) {}\n"
      "@lock_order(\"a\", \"b\")\n"
      "int function main() {\n"
      "  lock_acquire(\"b\");\n"
      "  lock_acquire(\"a\");\n"
      "  lock_release(\"a\");\n"
      "  lock_release(\"b\");\n"
      "  return 0;\n"
      "}\n");
  ASSERT_TRUE(run.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(run.diag, diag::kResourceViolation));
  ASSERT_TRUE(run.lock_violations_found >= 1u);
  ASSERT_TRUE(message_contains(run.diag, "violates @lock_order"));
}

TEST(NveResource, VerifierDuplicateNonReentrantLock) {
  VerifierRun run = run_verifier(
      "module main;\n"
      "void function lock_acquire(string name) {}\n"
      "void function lock_release(string name) {}\n"
      "@lock_order(\"a\", \"b\")\n"
      "int function main() {\n"
      "  lock_acquire(\"a\");\n"
      "  lock_acquire(\"a\");\n"
      "  lock_release(\"a\");\n"
      "  return 0;\n"
      "}\n");
  ASSERT_TRUE(run.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(run.diag, diag::kResourceViolation));
  ASSERT_TRUE(run.lock_violations_found >= 1u);
  ASSERT_TRUE(message_contains(run.diag, "non-reentrant lock"));
}

TEST(NveResource, VerifierValidLockOrderSucceeds) {
  VerifierRun run = run_verifier(
      "module main;\n"
      "void function lock_acquire(string name) {}\n"
      "void function lock_release(string name) {}\n"
      "@lock_order(\"a\", \"b\")\n"
      "int function main() {\n"
      "  lock_acquire(\"a\");\n"
      "  lock_release(\"a\");\n"
      "  lock_acquire(\"a\");\n"
      "  lock_acquire(\"b\");\n"
      "  lock_release(\"b\");\n"
      "  lock_release(\"a\");\n"
      "  return 0;\n"
      "}\n");
  ASSERT_TRUE(!run.diag.has_errors());
  ASSERT_EQ(count_diagnostic_code(run.diag, diag::kResourceViolation),
            std::size_t{0});
  ASSERT_EQ(run.lock_violations_found, std::size_t{0});
}

TEST(NveResource, VerifierStackUsageExceedsBudget) {
  VerifierRun run = run_verifier(
      "module main;\n"
      "@budget(\"stack\", 8)\n"
      "int function main() {\n"
      "  int x = 1;\n"
      "  int y = 2;\n"
      "  return x + y;\n"
      "}\n");
  ASSERT_TRUE(run.diag.has_errors());
  ASSERT_TRUE(has_diagnostic_code(run.diag, diag::kResourceViolation));
  ASSERT_TRUE(message_contains(run.diag, "estimated stack usage"));
}

// ---------------------------------------------------------------------------
// 4. Runtime ABI Tests (no global env mutations)
// ---------------------------------------------------------------------------

TEST(NveResource, RuntimeMonotonicClock) {
  const std::int64_t t1 = nrq_nve_monotonic_ms();
  const std::int64_t t2 = nrq_nve_monotonic_ms();
  ASSERT_TRUE(t1 >= 0);
  ASSERT_TRUE(t2 >= t1);
}

TEST(NveResource, RuntimeDeadlineWindow) {
  const std::int64_t now = nrq_nve_monotonic_ms();
  // Negative start or budget rejected.
  ASSERT_EQ(nrq_nve_resource_deadline_ok(-1, 100), 0);
  ASSERT_EQ(nrq_nve_resource_deadline_ok(now, -1), 0);
  // Zero budget at or before now is expired.
  ASSERT_EQ(nrq_nve_resource_deadline_ok(0, 0), 0);
  // Generous budget from now succeeds.
  ASSERT_EQ(nrq_nve_resource_deadline_ok(now, 60000), 1);
  // INT64_MAX budget is handled cleanly without signed overflow UB.
  ASSERT_EQ(nrq_nve_resource_deadline_ok(
                now, std::numeric_limits<std::int64_t>::max()),
            1);
}

TEST(NveResource, RuntimeRecursionDepthTracking) {
  // Drain any stale depth (saturates at 0).
  nrq_nve_recursion_leave();
  nrq_nve_recursion_leave();
  ASSERT_EQ(nrq_nve_recursion_depth(), std::int64_t{0});

  // max_depth = 0 forbids entering even once.
  ASSERT_EQ(nrq_nve_recursion_enter(0), 0);
  ASSERT_EQ(nrq_nve_recursion_depth(), std::int64_t{0});

  // max_depth = 2 allows two entries, rejects the third.
  ASSERT_EQ(nrq_nve_recursion_enter(2), 1);
  ASSERT_EQ(nrq_nve_recursion_depth(), std::int64_t{1});
  ASSERT_EQ(nrq_nve_recursion_enter(2), 1);
  ASSERT_EQ(nrq_nve_recursion_depth(), std::int64_t{2});
  ASSERT_EQ(nrq_nve_recursion_enter(2), 0);
  ASSERT_EQ(nrq_nve_recursion_depth(), std::int64_t{2});

  // Leave unwinds and saturates at 0.
  nrq_nve_recursion_leave();
  ASSERT_EQ(nrq_nve_recursion_depth(), std::int64_t{1});
  nrq_nve_recursion_leave();
  ASSERT_EQ(nrq_nve_recursion_depth(), std::int64_t{0});
  nrq_nve_recursion_leave();
  ASSERT_EQ(nrq_nve_recursion_depth(), std::int64_t{0});
}

TEST(NveResource, RuntimeLockAcquireReleaseOrdering) {
  // Negative lock ID rejected.
  ASSERT_EQ(nrq_nve_lock_acquire(-1), 0);

  // Strictly ascending acquisition succeeds.
  ASSERT_EQ(nrq_nve_lock_acquire(1), 1);
  ASSERT_EQ(nrq_nve_lock_acquire(2), 1);

  // Duplicate and inversion rejected without corrupting stack.
  ASSERT_EQ(nrq_nve_lock_acquire(2), 0);
  ASSERT_EQ(nrq_nve_lock_acquire(1), 0);

  // Release allows re-acquiring in valid order.
  nrq_nve_lock_release(2);
  nrq_nve_lock_release(1);
  // Unknown release is ignored cleanly.
  nrq_nve_lock_release(999);

  ASSERT_EQ(nrq_nve_lock_acquire(1), 1);
  nrq_nve_lock_release(1);
}

TEST(NveResource, S13RuntimeCountersHandleExtremeValuesSafely) {
  nrq_nve_recursion_leave();
  nrq_nve_recursion_leave();
  ASSERT_EQ(nrq_nve_recursion_enter(-1), 1);
  ASSERT_EQ(nrq_nve_recursion_depth(), std::int64_t{1});
  nrq_nve_recursion_leave();
  ASSERT_EQ(nrq_nve_recursion_depth(), std::int64_t{0});
  ASSERT_EQ(nrq_nve_recursion_enter(std::numeric_limits<std::int64_t>::max()),
            1);
  nrq_nve_recursion_leave();
  ASSERT_EQ(nrq_nve_recursion_depth(), std::int64_t{0});

  // Counter arithmetic rejects a charge that would overflow uint64 and
  // saturates release at zero instead of underflowing.
  ASSERT_EQ(nrq_nve_alloc_charge(std::numeric_limits<std::int64_t>::max()),
            1);
  ASSERT_EQ(nrq_nve_alloc_charge(std::numeric_limits<std::int64_t>::max()),
            1);
  ASSERT_EQ(nrq_nve_alloc_charge(2), 0);
  nrq_nve_alloc_release(std::numeric_limits<std::int64_t>::max());
  nrq_nve_alloc_release(std::numeric_limits<std::int64_t>::max());
  nrq_nve_alloc_release(std::numeric_limits<std::int64_t>::max());
  ASSERT_EQ(nrq_nve_alloc_charge(16), 1);
  nrq_nve_alloc_release(16);
}

TEST(NveResource, RuntimeAllocAndExecRejectNegative) {
  ASSERT_EQ(nrq_nve_alloc_charge(-1), 0);
  ASSERT_EQ(nrq_nve_alloc_charge(std::numeric_limits<std::int64_t>::min()), 0);
  nrq_nve_alloc_release(-10);
  ASSERT_EQ(nrq_nve_exec_charge(-1), 0);
  ASSERT_EQ(nrq_nve_exec_charge(std::numeric_limits<std::int64_t>::min()), 0);

  // Positive charge/release returns cleanly when no global limit is exceeded.
  ASSERT_EQ(nrq_nve_alloc_charge(16), 1);
  nrq_nve_alloc_release(16);
  ASSERT_EQ(nrq_nve_exec_charge(4), 1);
}
