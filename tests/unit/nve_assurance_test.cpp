// NVE 1.287-beta Phase S11 assurance unit tests: guarantee classification,
// inventory reporting, verification-record invariant validation, explicit
// diagnostics and lossless manifest round-tripping.

#include "test_harness.h"

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "nirqoba/Diagnostics/Diagnostic.h"
#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Diagnostics/DiagnosticRenderer.h"
#include "nirqoba/Frontend/Lexer.h"
#include "nirqoba/Frontend/Parser.h"
#include "nirqoba/Frontend/SourceFile.h"
#include "nirqoba/NVE/Assurance.h"
#include "nirqoba/NVE/StaticVerifier.h"
#include "nirqoba/NVE/VerificationIR.h"
#include "nirqoba/Sema/TypeChecker.h"
#include "nirqoba/TIR/Builder.h"
#include "nirqoba/TIR/IR.h"
#include "nirqoba/TIR/Verifier.h"

using namespace nirq;
using namespace nirq::nve;

namespace {

std::unique_ptr<Program> parse_source(const std::string& code,
                                      DiagnosticEngine& diag) {
  SourceFile source("nve_assurance_test.nrqba", code);
  Lexer lexer(source, diag);
  Parser parser(lexer.tokenize(), diag);
  return parser.parse_program();
}

const Diagnostic* find_diagnostic(const DiagnosticEngine& diag,
                                  const std::string& code) {
  for (const Diagnostic& diagnostic : diag.diagnostics()) {
    if (diagnostic.code == code) return &diagnostic;
  }
  return nullptr;
}

std::string wrap_main(const std::string& body) {
  return "int function main() {\n" + body + "\n  return 0;\n}\n";
}

Obligation make_obligation(std::uint64_t id,
                           ProofState state = ProofState::Proven) {
  Obligation obligation;
  obligation.id = id;
  obligation.function_symbol = "f";
  obligation.function_name = "f";
  obligation.source_text = "x > 0";
  obligation.contract_id = "contract-" + std::to_string(id);
  obligation.contract_scope = "function";
  obligation.state = state;
  if (state != ProofState::Proven)
    obligation.failure_category = "insufficient_information";
  return obligation;
}

FunctionVerification make_record() {
  FunctionVerification record;
  record.function_symbol = "f";
  record.function_name = "f";
  record.obligations.push_back(make_obligation(1));
  return record;
}

bool has_field(const std::vector<VerificationInvariantViolation>& violations,
               VerificationInvariantViolation::Field field) {
  for (const VerificationInvariantViolation& violation : violations) {
    if (violation.field == field) return true;
  }
  return false;
}

}  // namespace

// ------------------------------------------------------ guarantee classes

TEST(NveAssurance, GuaranteeClassNamesAreStable) {
  ASSERT_EQ(std::string(guarantee_class_name(GuaranteeClass::CompileTimeProven)),
            "compile_time_proven");
  ASSERT_EQ(
      std::string(guarantee_class_name(GuaranteeClass::CompileTimeRejected)),
      "compile_time_rejected");
  ASSERT_EQ(std::string(guarantee_class_name(GuaranteeClass::RuntimeEnforced)),
            "runtime_enforced");
  ASSERT_EQ(
      std::string(guarantee_class_name(GuaranteeClass::AssumedPrecondition)),
      "assumed_precondition");
  ASSERT_EQ(std::string(guarantee_class_name(GuaranteeClass::ExternalBoundary)),
            "external_boundary");
  ASSERT_EQ(std::string(guarantee_class_name(GuaranteeClass::AdvisoryUnproven)),
            "advisory_unproven");
  ASSERT_EQ(
      std::string(guarantee_class_name(GuaranteeClass::UnsupportedUnqualified)),
      "unsupported_unqualified");
  ASSERT_EQ(std::string(guarantee_class_name(GuaranteeClass::VacuouslyProven)),
            "vacuously_proven");
}

TEST(NveAssurance, ClassificationCoversEveryProofStateAndTrust) {
  Obligation obligation = make_obligation(1, ProofState::Proven);
  ASSERT_TRUE(classify_obligation(obligation) ==
              GuaranteeClass::CompileTimeProven);

  obligation.state = ProofState::Contradicted;
  ASSERT_TRUE(classify_obligation(obligation) ==
              GuaranteeClass::CompileTimeRejected);

  obligation.state = ProofState::Unproven;
  ASSERT_TRUE(classify_obligation(obligation) ==
              GuaranteeClass::AdvisoryUnproven);

  obligation.state = ProofState::Unsupported;
  ASSERT_TRUE(classify_obligation(obligation) ==
              GuaranteeClass::UnsupportedUnqualified);

  obligation.state = ProofState::RuntimeEnforced;
  ASSERT_TRUE(classify_obligation(obligation) ==
              GuaranteeClass::RuntimeEnforced);

  obligation.state = ProofState::Proven;
  obligation.trust = TrustClassification::Assumed;
  ASSERT_TRUE(classify_obligation(obligation) ==
              GuaranteeClass::AssumedPrecondition);

  obligation.trust = TrustClassification::External;
  ASSERT_TRUE(classify_obligation(obligation) ==
              GuaranteeClass::ExternalBoundary);
}

TEST(NveAssurance, ClassificationPrecedenceIsDeterministic) {
  // Unreachable clauses hold vacuously even when their state or trust would
  // otherwise classify them as rejected, external or assumed.
  Obligation unreachable = make_obligation(1, ProofState::Contradicted);
  unreachable.reachable = false;
  unreachable.trust = TrustClassification::External;
  ASSERT_TRUE(classify_obligation(unreachable) ==
              GuaranteeClass::VacuouslyProven);

  // External trust is reported before any compile-time rejection.
  Obligation external = make_obligation(2, ProofState::Contradicted);
  external.trust = TrustClassification::External;
  ASSERT_TRUE(classify_obligation(external) ==
              GuaranteeClass::ExternalBoundary);

  // A contradicted assumed precondition is still a compile-time rejection.
  Obligation contradicted_assumed =
      make_obligation(3, ProofState::Contradicted);
  contradicted_assumed.trust = TrustClassification::Assumed;
  ASSERT_TRUE(classify_obligation(contradicted_assumed) ==
              GuaranteeClass::CompileTimeRejected);

  // An assumed runtime-enforced obligation is an assumption, not runtime
  // enforcement.
  Obligation assumed_runtime = make_obligation(4, ProofState::RuntimeEnforced);
  assumed_runtime.trust = TrustClassification::Assumed;
  ASSERT_TRUE(classify_obligation(assumed_runtime) ==
              GuaranteeClass::AssumedPrecondition);
}

TEST(NveAssurance, InventoryCountsEveryClassAndFormatsExactly) {
  FunctionVerification record;
  record.function_symbol = "f";
  record.function_name = "f";

  record.obligations.push_back(make_obligation(1, ProofState::Proven));

  Obligation rejected = make_obligation(2, ProofState::Contradicted);
  record.obligations.push_back(rejected);

  Obligation runtime = make_obligation(3, ProofState::RuntimeEnforced);
  runtime.trust = TrustClassification::Verified;
  record.obligations.push_back(runtime);

  Obligation assumed = make_obligation(4, ProofState::Unproven);
  assumed.trust = TrustClassification::Assumed;
  record.obligations.push_back(assumed);

  Obligation external = make_obligation(5, ProofState::Unproven);
  external.trust = TrustClassification::External;
  record.obligations.push_back(external);

  record.obligations.push_back(make_obligation(6, ProofState::Unproven));
  record.obligations.push_back(make_obligation(7, ProofState::Unsupported));

  Obligation vacuous = make_obligation(8, ProofState::Unproven);
  vacuous.reachable = false;
  record.obligations.push_back(vacuous);

  const AssuranceInventory inventory = build_assurance_inventory({record});
  ASSERT_EQ(inventory.total, 8u);
  ASSERT_EQ(inventory.compile_time_proven, 1u);
  ASSERT_EQ(inventory.compile_time_rejected, 1u);
  ASSERT_EQ(inventory.runtime_enforced, 1u);
  ASSERT_EQ(inventory.assumed_precondition, 1u);
  ASSERT_EQ(inventory.external_boundary, 1u);
  ASSERT_EQ(inventory.advisory_unproven, 1u);
  ASSERT_EQ(inventory.unsupported_unqualified, 1u);
  ASSERT_EQ(inventory.vacuously_proven, 1u);
  ASSERT_EQ(
      format_assurance_inventory(inventory),
      "assurance: proven=1 rejected=1 runtime_enforced=1 assumed=1 external=1 "
      "advisory=1 unsupported=1 vacuous=1");
}

TEST(NveAssurance, EmptyInventoryFormatsAllZeros) {
  AssuranceInventory inventory;
  ASSERT_EQ(inventory.total, 0u);
  ASSERT_EQ(format_assurance_inventory(inventory),
            "assurance: proven=0 rejected=0 runtime_enforced=0 assumed=0 "
            "external=0 advisory=0 unsupported=0 vacuous=0");
}

// ------------------------------------------- verification-record invariants

TEST(NveAssurance, AcceptsWellFormedRecord) {
  FunctionVerification record = make_record();
  record.obligations.push_back(make_obligation(2, ProofState::Unproven));
  std::vector<VerificationInvariantViolation> violations;
  ASSERT_TRUE(validate_verification_record(record, violations));
  ASSERT_TRUE(violations.empty());
}

TEST(NveAssurance, RejectsZeroAndDuplicateObligationIds) {
  FunctionVerification record = make_record();
  record.obligations.push_back(make_obligation(0));
  record.obligations.push_back(make_obligation(1));
  std::vector<VerificationInvariantViolation> violations;
  ASSERT_FALSE(validate_verification_record(record, violations));
  ASSERT_EQ(violations.size(), 2u);
  ASSERT_TRUE(has_field(violations,
                        VerificationInvariantViolation::Field::ObligationId));
  ASSERT_EQ(violations[0].message.find("id 0") != std::string::npos, true);
  ASSERT_EQ(violations[1].message.find("duplicate obligation id 1") !=
                std::string::npos,
            true);
  ASSERT_EQ(invariant_field_name(
                VerificationInvariantViolation::Field::ObligationId),
            "obligation_id");
}

TEST(NveAssurance, RejectsSymbolMismatchEmptySymbolAndEmptyRecordSymbol) {
  FunctionVerification record = make_record();
  Obligation empty_symbol = make_obligation(2);
  empty_symbol.function_symbol.clear();
  record.obligations.push_back(empty_symbol);
  Obligation mismatched = make_obligation(3);
  mismatched.function_symbol = "g";
  record.obligations.push_back(mismatched);
  std::vector<VerificationInvariantViolation> violations;
  ASSERT_FALSE(validate_verification_record(record, violations));
  ASSERT_EQ(violations.size(), 2u);
  ASSERT_TRUE(has_field(violations,
                        VerificationInvariantViolation::Field::FunctionSymbol));
  ASSERT_TRUE(violations[0].message.find("empty function symbol") !=
              std::string::npos);
  ASSERT_TRUE(violations[1].message.find("does not match record symbol") !=
              std::string::npos);

  FunctionVerification nameless = make_record();
  nameless.function_symbol.clear();
  std::vector<VerificationInvariantViolation> nameless_violations;
  ASSERT_FALSE(
      validate_verification_record(nameless, nameless_violations));
  ASSERT_EQ(nameless_violations.size(), 2u);
  ASSERT_TRUE(has_field(nameless_violations,
                        VerificationInvariantViolation::Field::Record));
  ASSERT_TRUE(has_field(nameless_violations,
                        VerificationInvariantViolation::Field::FunctionSymbol));
  ASSERT_EQ(invariant_field_name(
                VerificationInvariantViolation::Field::FunctionSymbol),
            "function_symbol");
}

TEST(NveAssurance, RejectsMissingSourceContractIdentityAndScope) {
  FunctionVerification record = make_record();
  record.obligations[0].source_text.clear();
  record.obligations[0].contract_id.clear();
  record.obligations[0].contract_scope.clear();
  std::vector<VerificationInvariantViolation> violations;
  ASSERT_FALSE(validate_verification_record(record, violations));
  ASSERT_EQ(violations.size(), 3u);
  ASSERT_TRUE(has_field(violations,
                        VerificationInvariantViolation::Field::SourceText));
  ASSERT_TRUE(has_field(
      violations, VerificationInvariantViolation::Field::ContractIdentity));
  ASSERT_TRUE(has_field(violations,
                        VerificationInvariantViolation::Field::ContractScope));
  ASSERT_EQ(invariant_field_name(
                VerificationInvariantViolation::Field::ContractIdentity),
            "contract_identity");
}

TEST(NveAssurance, RejectsFailureCategoryStateMismatch) {
  FunctionVerification record = make_record();
  record.obligations[0].failure_category = "insufficient_information";
  Obligation missing = make_obligation(2, ProofState::Unproven);
  missing.failure_category.clear();
  record.obligations.push_back(missing);
  std::vector<VerificationInvariantViolation> violations;
  ASSERT_FALSE(validate_verification_record(record, violations));
  ASSERT_EQ(violations.size(), 2u);
  ASSERT_TRUE(has_field(
      violations, VerificationInvariantViolation::Field::FailureCategory));
  ASSERT_TRUE(violations[0].message.find("proven obligation carries failure "
                                        "category") != std::string::npos);
  ASSERT_TRUE(violations[1].message.find("non-proven obligation (unproven) "
                                        "has no failure category") !=
              std::string::npos);
  ASSERT_EQ(invariant_field_name(
                VerificationInvariantViolation::Field::FailureCategory),
            "failure_category");
}

TEST(NveAssurance, ValidatesAllRecordsAndReportsEveryViolation) {
  FunctionVerification valid = make_record();
  FunctionVerification invalid = make_record();
  invalid.obligations[0].id = 0;
  invalid.obligations[0].source_text.clear();
  std::vector<VerificationInvariantViolation> violations;
  ASSERT_FALSE(
      validate_verification_records({valid, invalid}, violations));
  ASSERT_EQ(violations.size(), 2u);
  ASSERT_TRUE(has_field(violations,
                        VerificationInvariantViolation::Field::ObligationId));
  ASSERT_TRUE(has_field(violations,
                        VerificationInvariantViolation::Field::SourceText));
}

TEST(NveAssurance, ManifestRoundTripRemainsLosslessForUnusualRecords) {
  FunctionVerification record = make_record();
  record.obligations[0].contract_id.clear();
  record.obligations[0].contract_scope.clear();
  const std::string manifest = encode_manifest({record});
  std::vector<Obligation> decoded;
  ASSERT_TRUE(decode_manifest(manifest, decoded));
  ASSERT_EQ(decoded.size(), 1u);
  ASSERT_TRUE(decoded[0].contract_id.empty());
  ASSERT_TRUE(decoded[0].contract_scope.empty());

  // The codec preserves the record; explicit validation is what rejects it.
  std::vector<VerificationInvariantViolation> violations;
  ASSERT_FALSE(validate_verification_records({record}, violations));
  ASSERT_EQ(violations.size(), 2u);
}

// --------------------------------------------------------- engine wiring

TEST(NveAssurance, StaticVerifierSummaryCountsRuntimeEnforced) {
  DiagnosticEngine diag;
  auto program = parse_source(
      "int function check(int x) {\n"
      "  verify runtime { assert x > 0; }\n"
      "  return x;\n"
      "}\n"
      "int function main() { return check(3); }\n",
      diag);
  ASSERT_TRUE(program != nullptr);
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*program));
  ASSERT_FALSE(diag.has_errors());

  std::unordered_map<std::string, const FunctionDecl*> symbols;
  std::unordered_map<const FunctionDecl*, std::string> declarations;
  for (const std::unique_ptr<FunctionDecl>& function : program->functions()) {
    if (!function || !function->has_body() || function->is_generic()) continue;
    const std::string symbol =
        function->has_link_symbol() ? function->link_symbol() : function->name();
    symbols[symbol] = function.get();
    declarations[function.get()] = symbol;
  }
  StaticVerifier verifier(diag, std::move(symbols), std::move(declarations));
  const VerificationSummary summary = verifier.run({program.get()});
  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(summary.runtime_enforced, 1u);
  ASSERT_EQ(summary.proven, 0u);
  ASSERT_EQ(summary.total, 1u);
}

TEST(NveAssurance, NRQ3078KeepsHelpAndIsNeverSuppressedAsWarning) {
  DiagnosticEngine diag;
  diag.error_with_fix(diag::kVerificationInvariantViolation, SourceLocation{},
                      "internal: NVE verification invariant violation",
                      "an NVE verification record must satisfy its structural "
                      "and classification invariants",
                      "repair the record before lowering");
  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(diag.warning_count(), 0u);
  DiagnosticRenderOptions options;
  options.suppress_warnings = true;
  const std::string human =
      format_diagnostic(diag.diagnostics().front(), nullptr, options);
  ASSERT_TRUE(human.find("error[NRQ3078]") != std::string::npos);
  ASSERT_TRUE(human.find("= help:") != std::string::npos);
  ASSERT_TRUE(human.find("= suggestion:") != std::string::npos);
}

TEST(NveAssurance, S13RecordInvariantMutationAndClassificationMatrix) {
  FunctionVerification record;
  record.function_symbol = "f_odd.symbol-1";
  record.function_name = "f_odd.symbol-1";
  Obligation obligation = make_obligation(7, ProofState::RuntimeEnforced);
  obligation.function_symbol = record.function_symbol;
  obligation.function_name = record.function_name;
  obligation.source_text = "x >= 0 && x < 1024";
  obligation.contract_id = "contract-odd:7";
  obligation.contract_scope = "function";
  obligation.trust = TrustClassification::Verified;
  record.obligations.push_back(obligation);

  std::vector<VerificationInvariantViolation> violations;
  ASSERT_TRUE(validate_verification_records({record}, violations));
  ASSERT_TRUE(violations.empty());
  const std::string manifest = encode_manifest({record});
  std::vector<Obligation> decoded;
  ASSERT_TRUE(decode_manifest(manifest, decoded));
  ASSERT_EQ(decoded.size(), std::size_t{1});
  ASSERT_TRUE(decoded[0].id == obligation.id);
  ASSERT_TRUE(decoded[0].state == ProofState::RuntimeEnforced);
  ASSERT_TRUE(decoded[0].trust == TrustClassification::Verified);
  ASSERT_EQ(decoded[0].source_text, obligation.source_text);
  ASSERT_EQ(decoded[0].contract_id, obligation.contract_id);
  ASSERT_EQ(decoded[0].contract_scope, obligation.contract_scope);

  // Each structural invariant is independently enforced.
  {
    FunctionVerification bad = record;
    bad.obligations[0].id = 0;
    std::vector<VerificationInvariantViolation> v;
    ASSERT_FALSE(validate_verification_records({bad}, v));
    ASSERT_TRUE(has_field(v, VerificationInvariantViolation::Field::ObligationId));
  }
  {
    FunctionVerification bad = record;
    bad.obligations[0].source_text.clear();
    std::vector<VerificationInvariantViolation> v;
    ASSERT_FALSE(validate_verification_records({bad}, v));
    ASSERT_TRUE(has_field(v, VerificationInvariantViolation::Field::SourceText));
  }
  {
    FunctionVerification bad = record;
    bad.obligations[0].function_symbol = "other";
    std::vector<VerificationInvariantViolation> v;
    ASSERT_FALSE(validate_verification_records({bad}, v));
    ASSERT_TRUE(has_field(v, VerificationInvariantViolation::Field::FunctionSymbol));
  }
  {
    FunctionVerification bad = record;
    bad.obligations[0].contract_id.clear();
    bad.obligations[0].contract_scope.clear();
    std::vector<VerificationInvariantViolation> v;
    ASSERT_FALSE(validate_verification_records({bad}, v));
    ASSERT_TRUE(has_field(v, VerificationInvariantViolation::Field::ContractIdentity));
    ASSERT_TRUE(has_field(v, VerificationInvariantViolation::Field::ContractScope));
  }

  // Classification precedence for each proof state and trust classification.
  const ProofState states[] = {ProofState::Proven, ProofState::Contradicted,
                               ProofState::Unproven, ProofState::Unsupported,
                               ProofState::RuntimeEnforced};
  for (ProofState state : states) {
    Obligation unreachable = make_obligation(9, state);
    unreachable.reachable = false;
    unreachable.trust = TrustClassification::External;
    ASSERT_TRUE(classify_obligation(unreachable) ==
                GuaranteeClass::VacuouslyProven);
    Obligation external = make_obligation(10, state);
    external.trust = TrustClassification::External;
    ASSERT_TRUE(classify_obligation(external) ==
                GuaranteeClass::ExternalBoundary);
  }
  Obligation assumed_runtime = make_obligation(11, ProofState::RuntimeEnforced);
  assumed_runtime.trust = TrustClassification::Assumed;
  ASSERT_TRUE(classify_obligation(assumed_runtime) ==
              GuaranteeClass::AssumedPrecondition);
  Obligation assumed_contradicted =
      make_obligation(12, ProofState::Contradicted);
  assumed_contradicted.trust = TrustClassification::Assumed;
  ASSERT_TRUE(classify_obligation(assumed_contradicted) ==
              GuaranteeClass::CompileTimeRejected);
  const AssuranceInventory inventory = build_assurance_inventory({record});
  ASSERT_EQ(inventory.total, std::size_t{1});
  ASSERT_EQ(inventory.runtime_enforced, std::size_t{1});
}

TEST(NveAssurance, TirVerifierEmitsNRQ3078ForRecordInvariantViolation) {
  DiagnosticEngine diag;
  auto program = parse_source(
      wrap_main("  int x = 5;\n  verify { assert x == 5; }"), diag);
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*program));
  ASSERT_FALSE(diag.has_errors());

  TirBuilder builder(diag);
  auto module = builder.lower(*program);
  ASSERT_TRUE(module != nullptr);
  ASSERT_FALSE(diag.has_errors());

  tir::Function* main_function = nullptr;
  for (auto& function : module->functions()) {
    if (function && function->name() == "main") main_function = function.get();
  }
  ASSERT_TRUE(main_function != nullptr);
  ASSERT_TRUE(main_function->verification() != nullptr);
  FunctionVerification altered = *main_function->verification();
  ASSERT_FALSE(altered.obligations.empty());
  altered.obligations[0].failure_category = "insufficient_information";
  main_function->set_verification(altered);

  DiagnosticEngine verify_diag;
  ASSERT_FALSE(verify_tir_module(*module, verify_diag));
  const Diagnostic* diagnostic =
      find_diagnostic(verify_diag, diag::kVerificationInvariantViolation);
  ASSERT_TRUE(diagnostic != nullptr);
  ASSERT_TRUE(diagnostic->message.find("failure_category") !=
              std::string::npos);
  ASSERT_TRUE(diagnostic->message.find("main") != std::string::npos);
}
