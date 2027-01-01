// NVE 1.171-beta unit tests: integer domain, verification IR, static verifier
// through Sema, rejection engine, contracts, and TIR obligation integrity.

#include "test_harness.h"

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Diagnostics/SourceLocation.h"
#include "nirqoba/Frontend/Lexer.h"
#include "nirqoba/Frontend/Parser.h"
#include "nirqoba/Frontend/SourceFile.h"
#include "nirqoba/NVE/IntegerDomain.h"
#include "nirqoba/NVE/StaticVerifier.h"
#include "nirqoba/NVE/VerificationIR.h"
#include "nirqoba/Sema/TypeChecker.h"
#include "nirqoba/TIR/Builder.h"
#include "nirqoba/TIR/IR.h"
#include "nirqoba/TIR/Printing.h"
#include "nirqoba/TIR/Verifier.h"

using namespace nirq;
using namespace std;
using namespace nirq::nve;

namespace {

IntType sig(unsigned bits) { return IntType{true, bits}; }
IntType uns(unsigned bits) { return IntType{false, bits}; }

IntRange constant(IntType type, std::uint64_t raw) {
  return IntRange::constant(type, raw);
}

IntRange s64(long long value) {
  return IntRange::constant(sig(64), static_cast<std::uint64_t>(value));
}

std::unique_ptr<Program> parse_source(const std::string& code,
                                      DiagnosticEngine& diag) {
  SourceFile source("nve_test.nrqba", code);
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

bool diagnostic_message_contains(const DiagnosticEngine& diag,
                                 const std::string& code,
                                 const std::string& needle) {
  for (const Diagnostic& diagnostic : diag.diagnostics()) {
    if (diagnostic.code == code &&
        diagnostic.message.find(needle) != std::string::npos)
      return true;
  }
  return false;
}

bool diagnostic_help_contains(const DiagnosticEngine& diag,
                              const std::string& code,
                              const std::string& needle) {
  for (const Diagnostic& diagnostic : diag.diagnostics()) {
    if (diagnostic.code == code &&
        diagnostic.help.find(needle) != std::string::npos)
      return true;
  }
  return false;
}

struct VerifiedProgram {
  DiagnosticEngine diag;
  std::unique_ptr<Program> program;
  bool checked = false;
};

// Parses and runs Sema (which runs the static verifier) on a program that
// declares `main`. `body` is the list of additional declarations placed before
// main, and `main_body` is the body of main.
void check_program(VerifiedProgram& result, const std::string& source) {
  result.program = parse_source(source, result.diag);
  if (result.diag.has_errors() || !result.program) return;
  TypeChecker checker(result.diag);
  result.checked = checker.check(*result.program);
}

std::string wrap_main(const std::string& main_body) {
  return "int function main() {\n" + main_body + "\n  return 0;\n}\n";
}

}  // namespace

// ------------------------------------------------------------ integer domain

TEST(NveIntegerDomain, BitHelpersWrapAndExtend) {
  ASSERT_EQ(mask_for_bits(8), 0xFFULL);
  ASSERT_EQ(mask_for_bits(64), ~0ULL);
  ASSERT_EQ(wrap_bits(0x1FFULL, 8), 0xFFULL);
  ASSERT_EQ(signed_bits(0xFFULL, 8), -1);
  ASSERT_EQ(signed_bits(0x80ULL, 8), -128);
  ASSERT_EQ(signed_bits(0x7FULL, 8), 127);
  ASSERT_EQ(min_bits(sig(8)), 0x80ULL);
  ASSERT_EQ(max_bits(sig(8)), 0x7FULL);
  ASSERT_EQ(min_bits(uns(8)), 0ULL);
  ASSERT_EQ(max_bits(uns(8)), 0xFFULL);
  ASSERT_EQ(max_bits(sig(64)), 0x7FFFFFFFFFFFFFFFULL);
  ASSERT_EQ(max_bits(uns(64)), 0xFFFFFFFFFFFFFFFFULL);
}

TEST(NveIntegerDomain, CompareHonoursSignedness) {
  ASSERT_EQ(compare_int(0xFFFFFFFFFFFFFFFFULL, 1ULL, sig(64)), -1);
  ASSERT_EQ(compare_int(0xFFFFFFFFFFFFFFFFULL, 1ULL, uns(64)), 1);
  ASSERT_EQ(compare_int(0xFFULL, 0ULL, sig(8)), -1);
  ASSERT_EQ(compare_int(0xFFULL, 0ULL, uns(8)), 1);
  ASSERT_EQ(compare_int(5, 5, sig(32)), 0);
}

TEST(NveIntegerDomain, RangeConstructionAndMembership) {
  IntRange range = IntRange::range(sig(8), 0x10ULL, 0xF0ULL);
  // Endpoints that are inverted under signed comparison (16 > -16) become Top.
  ASSERT_TRUE(range.is_top());

  IntRange small = IntRange::range(sig(8), static_cast<std::uint64_t>(-5),
                                   10);
  ASSERT_TRUE(small.contains(static_cast<std::uint64_t>(-5)));
  ASSERT_TRUE(small.contains(0));
  ASSERT_TRUE(small.contains(10));
  ASSERT_FALSE(small.contains(11));
  ASSERT_FALSE(small.contains(static_cast<std::uint64_t>(-6)));
  ASSERT_FALSE(small.is_full_domain());

  IntRange full = IntRange::full(uns(16));
  ASSERT_TRUE(full.is_full_domain());
  ASSERT_TRUE(full.contains(0xFFFF));
  ASSERT_FALSE(IntRange::top(uns(16)).is_singleton());
  ASSERT_TRUE(IntRange::bottom(sig(8)).is_bottom());
}

TEST(NveIntegerDomain, JoinIntersectAndWiden) {
  IntRange low = IntRange::range(sig(64), 0, 5);
  IntRange high = IntRange::range(sig(64), 10, 20);
  ASSERT_TRUE(intersect_ranges(low, high).is_bottom());
  IntRange joined = join_ranges(low, high);
  ASSERT_FALSE(joined.is_top());
  ASSERT_EQ(joined.lo, 0ULL);
  ASSERT_EQ(joined.hi, 20ULL);

  IntRange middle = IntRange::range(sig(64), 3, 8);
  IntRange overlap = intersect_ranges(low, middle);
  ASSERT_EQ(overlap.lo, 3ULL);
  ASSERT_EQ(overlap.hi, 5ULL);

  ASSERT_TRUE(widen_range(low, overlap).lo == low.lo &&
              widen_range(low, overlap).hi == low.hi);
  ASSERT_TRUE(widen_range(overlap, low).is_top());
  ASSERT_TRUE(widen_range(overlap, high).is_top());
  ASSERT_TRUE(join_ranges(IntRange::full(sig(8)), constant(sig(8), 1)).is_top());
}

TEST(NveIntegerDomain, AdditionDetectsSignedAndUnsignedOverflow) {
  ArithResult exact = add_ranges(s64(10), s64(20));
  ASSERT_FALSE(exact.wrapped);
  ASSERT_TRUE(exact.range.is_singleton());
  ASSERT_EQ(exact.range.lo, 30ULL);

  ArithResult max_plus_one =
      add_ranges(constant(sig(64), 0x7FFFFFFFFFFFFFFFULL), s64(1));
  ASSERT_TRUE(max_plus_one.wrapped);
  ASSERT_TRUE(max_plus_one.range.is_top());

  ArithResult min_minus_one =
      add_ranges(constant(sig(64), 0x8000000000000000ULL), s64(-1));
  ASSERT_TRUE(min_minus_one.wrapped);

  ArithResult unsigned_wrap =
      add_ranges(constant(uns(8), 255), constant(uns(8), 1));
  ASSERT_TRUE(unsigned_wrap.wrapped);
  ASSERT_TRUE(unsigned_wrap.range.is_top());

  ArithResult range_sum =
      add_ranges(IntRange::range(sig(64), 0, 10), IntRange::range(sig(64), 0, 5));
  ASSERT_FALSE(range_sum.wrapped);
  ASSERT_EQ(range_sum.range.lo, 0ULL);
  ASSERT_EQ(range_sum.range.hi, 15ULL);

  ArithResult unknown = add_ranges(IntRange::top(sig(64)), s64(1));
  ASSERT_TRUE(unknown.wrapped);
  ASSERT_TRUE(unknown.range.is_top());
}

TEST(NveIntegerDomain, SubtractionDetectsUnderflow) {
  ArithResult exact = sub_ranges(s64(10), s64(3));
  ASSERT_FALSE(exact.wrapped);
  ASSERT_EQ(exact.range.lo, 7ULL);

  ArithResult zero_minus_one = sub_ranges(s64(0), s64(1));
  ASSERT_FALSE(zero_minus_one.wrapped);
  ASSERT_EQ(signed_bits(zero_minus_one.range.lo, 64), -1);

  ArithResult unsigned_underflow =
      sub_ranges(constant(uns(8), 0), constant(uns(8), 1));
  ASSERT_TRUE(unsigned_underflow.wrapped);

  ArithResult min_minus_one =
      sub_ranges(constant(sig(64), 0x8000000000000000ULL), s64(1));
  ASSERT_TRUE(min_minus_one.wrapped);
  ASSERT_TRUE(min_minus_one.range.is_top());
}

TEST(NveIntegerDomain, MultiplicationDetectsOverflow) {
  ArithResult exact = mul_ranges(s64(6), s64(7));
  ASSERT_FALSE(exact.wrapped);
  ASSERT_EQ(exact.range.lo, 42ULL);

  ArithResult negative = mul_ranges(IntRange::range(sig(64),
                                                    static_cast<std::uint64_t>(-3),
                                                    static_cast<std::uint64_t>(-2)),
                                    IntRange::range(sig(64),
                                                    static_cast<std::uint64_t>(-5),
                                                    static_cast<std::uint64_t>(-4)));
  ASSERT_FALSE(negative.wrapped);
  ASSERT_EQ(signed_bits(negative.range.lo, 64), 8);
  ASSERT_EQ(signed_bits(negative.range.hi, 64), 15);

  ArithResult overflow =
      mul_ranges(constant(sig(64), 1ULL << 62), s64(4));
  ASSERT_TRUE(overflow.wrapped);
  ASSERT_TRUE(overflow.range.is_top());

  ArithResult unsigned_wrap =
      mul_ranges(constant(uns(8), 16), constant(uns(8), 16));
  ASSERT_TRUE(unsigned_wrap.wrapped);
}

TEST(NveIntegerDomain, DivisionReportsZeroAndMinimumOverflow) {
  ArithResult exact = div_ranges(s64(10), s64(2));
  ASSERT_FALSE(exact.div_by_zero);
  ASSERT_FALSE(exact.wrapped);
  ASSERT_EQ(exact.range.lo, 5ULL);

  ArithResult by_zero = div_ranges(s64(10), s64(0));
  ASSERT_TRUE(by_zero.div_by_zero);
  ASSERT_TRUE(by_zero.range.is_top());

  ArithResult maybe_zero =
      div_ranges(s64(10), IntRange::range(sig(64), 0, 2));
  ASSERT_TRUE(maybe_zero.div_by_zero);
  ASSERT_TRUE(maybe_zero.range.is_top());

  ArithResult unsigned_exact =
      div_ranges(constant(uns(8), 10), constant(uns(8), 3));
  ASSERT_FALSE(unsigned_exact.div_by_zero);
  ASSERT_EQ(unsigned_exact.range.lo, 3ULL);

  ArithResult min_div_minus_one =
      div_ranges(constant(sig(64), 0x8000000000000000ULL), s64(-1));
  ASSERT_TRUE(min_div_minus_one.wrapped);
  ASSERT_TRUE(min_div_minus_one.range.is_top());
}

TEST(NveIntegerDomain, RemainderHandlesZeroAndConstants) {
  ArithResult exact = rem_ranges(s64(10), s64(3));
  ASSERT_FALSE(exact.div_by_zero);
  ASSERT_EQ(exact.range.lo, 1ULL);

  ArithResult negative = rem_ranges(s64(-7), s64(3));
  ASSERT_FALSE(negative.div_by_zero);
  ASSERT_EQ(signed_bits(negative.range.lo, 64), -1);

  ArithResult by_zero = rem_ranges(s64(5), s64(0));
  ASSERT_TRUE(by_zero.div_by_zero);

  ArithResult min_mod_minus_one =
      rem_ranges(constant(sig(64), 0x8000000000000000ULL), s64(-1));
  ASSERT_FALSE(min_mod_minus_one.div_by_zero);
  ASSERT_EQ(min_mod_minus_one.range.lo, 0ULL);

  ArithResult unsigned_exact =
      rem_ranges(constant(uns(8), 17), constant(uns(8), 5));
  ASSERT_EQ(unsigned_exact.range.lo, 2ULL);
}

TEST(NveIntegerDomain, NegationAndBitwiseNot) {
  ArithResult negated = negate_range(s64(5));
  ASSERT_FALSE(negated.wrapped);
  ASSERT_EQ(signed_bits(negated.range.lo, 64), -5);

  ArithResult min_negated =
      negate_range(constant(sig(64), 0x8000000000000000ULL));
  ASSERT_TRUE(min_negated.wrapped);
  ASSERT_TRUE(min_negated.range.is_top());

  ArithResult complemented = bitwise_not_range(s64(0));
  ASSERT_EQ(signed_bits(complemented.range.lo, 64), -1);

  ArithResult complement_range = bitwise_not_range(IntRange::range(sig(64), 0, 5));
  ASSERT_TRUE(complement_range.range.is_top());
}

TEST(NveIntegerDomain, BitwiseBinaryAndShifts) {
  ArithResult and_result =
      bitwise_binary_ranges(constant(uns(8), 0xF0), constant(uns(8), 0x3C), 0);
  ASSERT_EQ(and_result.range.lo, 0x30ULL);
  ArithResult or_result =
      bitwise_binary_ranges(constant(uns(8), 0xF0), constant(uns(8), 0x3C), 1);
  ASSERT_EQ(or_result.range.lo, 0xFCULL);
  ArithResult xor_result =
      bitwise_binary_ranges(constant(uns(8), 0xF0), constant(uns(8), 0x3C), 2);
  ASSERT_EQ(xor_result.range.lo, 0xCCULL);
  ASSERT_TRUE(bitwise_binary_ranges(IntRange::range(uns(8), 0, 255),
                                    constant(uns(8), 1), 0)
                  .range.is_top());

  ArithResult shift_left = shift_ranges(s64(1), s64(4), true, false);
  ASSERT_FALSE(shift_left.unsupported);
  ASSERT_EQ(shift_left.range.lo, 16ULL);

  ArithResult shift_too_far = shift_ranges(s64(1), s64(64), true, false);
  ASSERT_TRUE(shift_too_far.unsupported);
  ASSERT_TRUE(shift_too_far.range.is_top());

  ArithResult shift_negative = shift_ranges(s64(1), s64(-1), true, false);
  ASSERT_TRUE(shift_negative.unsupported);

  ArithResult arithmetic_right =
      shift_ranges(constant(sig(8), 0x80), constant(sig(8), 1), false, true);
  ASSERT_EQ(arithmetic_right.range.lo, 0xC0ULL);

  ArithResult logical_right =
      shift_ranges(constant(uns(8), 0x80), constant(uns(8), 1), false, false);
  ASSERT_EQ(logical_right.range.lo, 0x40ULL);
}

TEST(NveIntegerDomain, CastsTruncateWidenAndExtend) {
  bool truncated = false;
  IntRange narrow = cast_range(s64(300), uns(8), truncated);
  ASSERT_TRUE(truncated);
  ASSERT_TRUE(narrow.is_top());

  truncated = false;
  IntRange fits = cast_range(s64(100), uns(8), truncated);
  ASSERT_FALSE(truncated);
  ASSERT_TRUE(fits.is_singleton());
  ASSERT_EQ(fits.lo, 100ULL);

  IntRange sign_extended =
      cast_range(s64(-1), uns(64), truncated);
  ASSERT_FALSE(truncated);
  ASSERT_EQ(sign_extended.lo, 0xFFFFFFFFFFFFFFFFULL);

  IntRange widening =
      cast_range(constant(uns(8), 255), sig(64), truncated);
  ASSERT_FALSE(truncated);
  ASSERT_EQ(widening.lo, 255ULL);

  IntRange signed_to_signed =
      cast_range(constant(sig(8), 0xFF), sig(64), truncated);
  ASSERT_EQ(signed_bits(signed_to_signed.lo, 64), -1);

  IntRange signed_narrow_inside =
      cast_range(s64(-10), sig(8), truncated);
  ASSERT_FALSE(truncated);
  ASSERT_EQ(signed_bits(signed_narrow_inside.lo, 8), -10);

  IntRange top_cast = cast_range(IntRange::top(sig(64)), uns(8), truncated);
  ASSERT_TRUE(top_cast.is_top());
}

TEST(NveIntegerDomain, ComparisonsRespectTypeBounds) {
  ASSERT_EQ(compare_ranges(2, s64(1), s64(5), sig(64)), Truth::True);
  ASSERT_EQ(compare_ranges(2, s64(5), s64(1), sig(64)), Truth::False);
  ASSERT_EQ(compare_ranges(0, s64(5), s64(5), sig(64)), Truth::True);
  ASSERT_EQ(compare_ranges(0, s64(5), s64(6), sig(64)), Truth::False);
  ASSERT_EQ(compare_ranges(1, s64(5), s64(6), sig(64)), Truth::True);
  ASSERT_EQ(compare_ranges(4, s64(5), s64(1), sig(64)), Truth::True);
  ASSERT_EQ(compare_ranges(5, s64(5), s64(5), sig(64)), Truth::True);

  // An unknown unsigned value is still always >= 0 and <= its maximum.
  ASSERT_EQ(compare_ranges(5, IntRange::top(uns(64)),
                           constant(uns(64), 0), uns(64)),
            Truth::True);
  ASSERT_EQ(compare_ranges(3, IntRange::top(uns(64)),
                           constant(uns(64), 0xFFFFFFFFFFFFFFFFULL), uns(64)),
            Truth::True);
  // An unknown signed value is not always positive or always negative.
  ASSERT_EQ(compare_ranges(4, IntRange::top(sig(64)), s64(0), sig(64)),
            Truth::Unknown);
  ASSERT_EQ(compare_ranges(2, IntRange::top(sig(64)), s64(0), sig(64)),
            Truth::Unknown);
  ASSERT_EQ(compare_ranges(2, s64(-5), s64(-3), sig(64)), Truth::True);
  ASSERT_EQ(compare_ranges(2, s64(-5), s64(10), sig(64)), Truth::True);
}

TEST(NveIntegerDomain, BooleanTruthTables) {
  ASSERT_EQ(truth_not(Truth::True), Truth::False);
  ASSERT_EQ(truth_not(Truth::False), Truth::True);
  ASSERT_EQ(truth_not(Truth::Unknown), Truth::Unknown);
  ASSERT_EQ(truth_and(Truth::False, Truth::Unknown), Truth::False);
  ASSERT_EQ(truth_and(Truth::True, Truth::Unknown), Truth::Unknown);
  ASSERT_EQ(truth_and(Truth::True, Truth::True), Truth::True);
  ASSERT_EQ(truth_or(Truth::True, Truth::Unknown), Truth::True);
  ASSERT_EQ(truth_or(Truth::False, Truth::Unknown), Truth::Unknown);
  ASSERT_EQ(truth_or(Truth::False, Truth::False), Truth::False);
}

// --------------------------------------------------------- verification IR

namespace {

Obligation make_obligation(std::uint64_t id, ProofState state,
                           const std::string& source) {
  Obligation obligation;
  obligation.id = id;
  obligation.kind = ObligationKind::Assert;
  obligation.function_symbol = "main";
  obligation.function_name = "main";
  obligation.location.file = "test.nrqba";
  obligation.location.line = 4;
  obligation.location.column = 21;
  obligation.location.offset = 42;
  obligation.location.length = static_cast<std::uint32_t>(source.size());
  obligation.source_text = source;
  obligation.type_info = "bool";
  obligation.control_flow_context = "entry";
  obligation.state = state;
  obligation.inferred = "x = 5";
  obligation.explanation = "explanation text";
  obligation.guidance = "guidance text";
  return obligation;
}

}  // namespace

TEST(NveVerificationIR, ProofStateAndKindNamesRoundTrip) {
  ASSERT_EQ(proof_state_name(ProofState::Proven), "proven");
  ASSERT_EQ(proof_state_name(ProofState::Contradicted), "contradicted");
  ASSERT_EQ(proof_state_name(ProofState::Unproven), "unproven");
  ASSERT_EQ(proof_state_name(ProofState::Unsupported), "unsupported");
  ASSERT_EQ(obligation_kind_name(ObligationKind::Require), "require");
  ASSERT_EQ(obligation_kind_name(ObligationKind::Assert), "assert");

  for (ProofState state :
       {ProofState::Proven, ProofState::Contradicted, ProofState::Unproven,
        ProofState::Unsupported, ProofState::RuntimeEnforced}) {
    ProofState parsed = ProofState::Proven;
    ASSERT_TRUE(parse_proof_state(proof_state_name(state), parsed));
    ASSERT_TRUE(parsed == state);
  }
  ProofState rejected = ProofState::Proven;
  ASSERT_FALSE(parse_proof_state("assumed", rejected));
  ASSERT_FALSE(parse_proof_state("runtime-enforced", rejected));

  ObligationKind kind = ObligationKind::Assert;
  ASSERT_TRUE(parse_obligation_kind("require", kind));
  ASSERT_TRUE(kind == ObligationKind::Require);
  ASSERT_FALSE(parse_obligation_kind("assume", kind));
}

TEST(NveVerificationIR, FailedObligationDefinition) {
  Obligation proven = make_obligation(1, ProofState::Proven, "x == 5");
  ASSERT_FALSE(obligation_failed(proven));
  for (ProofState state :
       {ProofState::Contradicted, ProofState::Unproven, ProofState::Unsupported}) {
    Obligation failed = make_obligation(2, state, "x == 5");
    ASSERT_TRUE(obligation_failed(failed));
  }
  Obligation runtime_guard =
      make_obligation(3, ProofState::RuntimeEnforced, "x == 5");
  ASSERT_FALSE(obligation_failed(runtime_guard));
}

TEST(NveVerificationIR, ManifestRoundTripPreservesEveryField) {
  Obligation first = make_obligation(1, ProofState::Proven, "x == 5");
  first.dependencies = {7, 9};
  first.reachable = false;
  first.contract_id = "nve-0123456789abcdef";
  first.contract_scope = "loop";
  first.trust = TrustClassification::Assumed;
  Obligation second = make_obligation(2, ProofState::Contradicted,
                                      "a|b;c\nd \"quoted\" %41");
  second.kind = ObligationKind::Require;
  second.failure_category = "contradicted";
  second.rule = "range_analysis";
  second.function_symbol = "mod.fn";
  second.function_name = "fn";
  second.contract_id = "nve-fedcba9876543210";
  second.contract_scope = "call-site";
  second.trust = TrustClassification::External;

  FunctionVerification verification;
  verification.function_symbol = "main";
  verification.function_name = "main";
  verification.obligations = {first, second};

  const std::string manifest = encode_manifest({verification});
  ASSERT_TRUE(manifest.rfind("NVE-MANIFEST-V5|", 0) == 0);
  ASSERT_TRUE(manifest.find('\n') == std::string::npos);

  std::vector<Obligation> decoded;
  ASSERT_TRUE(decode_manifest(manifest, decoded));
  ASSERT_EQ(decoded.size(), 2u);
  ASSERT_EQ(decoded[0].id, 1u);
  ASSERT_EQ(decoded[0].dependencies.size(), 2u);
  ASSERT_EQ(decoded[0].dependencies[0], 7u);
  ASSERT_EQ(decoded[0].dependencies[1], 9u);
  ASSERT_FALSE(decoded[0].reachable);
  ASSERT_EQ(decoded[0].contract_id, "nve-0123456789abcdef");
  ASSERT_EQ(decoded[0].contract_scope, "loop");
  ASSERT_EQ(decoded[0].trust, TrustClassification::Assumed);
  ASSERT_EQ(decoded[1].source_text, second.source_text);
  ASSERT_EQ(decoded[1].kind, ObligationKind::Require);
  ASSERT_EQ(decoded[1].state, ProofState::Contradicted);
  ASSERT_EQ(decoded[1].failure_category, "contradicted");
  ASSERT_EQ(decoded[1].rule, "range_analysis");
  ASSERT_EQ(decoded[1].function_symbol, "mod.fn");
  ASSERT_EQ(decoded[1].contract_id, "nve-fedcba9876543210");
  ASSERT_EQ(decoded[1].contract_scope, "call-site");
  ASSERT_EQ(decoded[1].trust, TrustClassification::External);
  ASSERT_EQ(decoded[1].location.line, 4u);
  ASSERT_EQ(decoded[1].location.column, 21u);
  ASSERT_EQ(decoded[1].explanation, "explanation text");
  ASSERT_EQ(decoded[1].guidance, "guidance text");
}

TEST(NveVerificationIR, ManifestIsCanonicalOverFunctionOrder) {
  FunctionVerification zeta;
  zeta.function_symbol = "zeta";
  Obligation zeta_obligation = make_obligation(1, ProofState::Proven, "a == 1");
  zeta_obligation.function_symbol = "zeta";
  zeta_obligation.function_name = "zeta";
  zeta.obligations.push_back(zeta_obligation);
  FunctionVerification alpha;
  alpha.function_symbol = "alpha";
  Obligation alpha_obligation = make_obligation(1, ProofState::Proven, "b == 2");
  alpha_obligation.function_symbol = "alpha";
  alpha_obligation.function_name = "alpha";
  alpha.obligations.push_back(alpha_obligation);

  const std::string forward = encode_manifest({zeta, alpha});
  const std::string reverse = encode_manifest({alpha, zeta});
  ASSERT_EQ(forward, reverse);
  // Sorted by function symbol: alpha's record precedes zeta's.
  ASSERT_TRUE(forward.find("alpha") < forward.find("zeta"));
}

TEST(NveVerificationIR, ManifestDetectsTamperingAndMalformedInput) {
  FunctionVerification verification;
  verification.function_symbol = "main";
  verification.obligations.push_back(
      make_obligation(1, ProofState::Proven, "x == 5"));
  const std::string manifest = encode_manifest({verification});

  std::string tampered = manifest;
  const std::size_t position = tampered.find("proven");
  ASSERT_TRUE(position != std::string::npos);
  tampered.replace(position, 6, "unprove");
  std::vector<Obligation> decoded;
  ASSERT_FALSE(decode_manifest(tampered, decoded));

  ASSERT_FALSE(decode_manifest("NVE-MANIFEST-V0|deadbeef|0", decoded));
  ASSERT_FALSE(decode_manifest("not a manifest", decoded));
  ASSERT_FALSE(decode_manifest("", decoded));

  std::vector<Obligation> empty;
  ASSERT_TRUE(decode_manifest(encode_manifest({}), empty));
  ASSERT_TRUE(empty.empty());
}

TEST(NveVerificationIR, ManifestDecoderRejectsNonCanonicalInput) {
  Obligation obligation = make_obligation(1, ProofState::Proven, "x == 5");
  obligation.dependencies = {7, 9};
  const std::string record = encode_obligation_record(obligation);

  auto split_record = [](const std::string& r) {
    std::vector<std::string> fields;
    std::size_t start = 0;
    while (true) {
      const std::size_t bar = r.find('|', start);
      if (bar == std::string::npos) {
        fields.push_back(r.substr(start));
        return fields;
      }
      fields.push_back(r.substr(start, bar - start));
      start = bar + 1;
    }
  };
  auto join_fields = [](const std::vector<std::string>& fields) {
    std::string out;
    for (std::size_t i = 0; i < fields.size(); ++i) {
      if (i > 0) out.push_back('|');
      out += fields[i];
    }
    return out;
  };
  auto make_manifest = [](const std::string& count,
                          const std::string& records) {
    char digest[32];
    std::snprintf(digest, sizeof(digest), "%016llx",
                  static_cast<unsigned long long>(fnv1a64(records)));
    std::string out = "NVE-MANIFEST-V5|";
    out += digest;
    out += "|";
    out += count;
    if (!records.empty()) {
      out += ";";
      out += records;
    }
    return out;
  };
  auto replace_field = [&](std::size_t index, const std::string& value) {
    std::vector<std::string> fields = split_record(record);
    fields[index] = value;
    return join_fields(fields);
  };

  std::vector<Obligation> decoded;
  const std::string baseline = make_manifest("1", record);
  ASSERT_TRUE(decode_manifest(baseline, decoded));
  ASSERT_EQ(decoded.size(), 1u);

  // Non-canonical integer spellings that std::stoull/std::stoll tolerate are
  // rejected even when the digest is valid.
  ASSERT_FALSE(decode_manifest(make_manifest("1", replace_field(3, "+1")), decoded));
  ASSERT_FALSE(decode_manifest(make_manifest("1", replace_field(3, "01")), decoded));
  ASSERT_FALSE(decode_manifest(make_manifest("1", replace_field(3, " 1")), decoded));
  ASSERT_FALSE(decode_manifest(make_manifest("1", replace_field(3, "1x")), decoded));
  ASSERT_FALSE(decode_manifest(make_manifest("1", replace_field(10, "04")), decoded));
  ASSERT_FALSE(decode_manifest(make_manifest("1", replace_field(8, "07,9")), decoded));
  ASSERT_FALSE(decode_manifest(make_manifest("1", replace_field(8, "7,9,")), decoded));
  ASSERT_FALSE(decode_manifest(make_manifest("1", replace_field(24, "-0")), decoded));
  ASSERT_FALSE(decode_manifest(make_manifest("1", replace_field(24, "+1")), decoded));

  // Percent-encoded fields must be exactly the canonical encoder output.
  std::vector<std::string> fields = split_record(record);
  ASSERT_TRUE(fields[14].find('%') != std::string::npos);
  std::string lowered = fields[14];
  const std::size_t escape = lowered.find('%');
  ASSERT_TRUE(escape + 1 < lowered.size());
  if (lowered[escape + 1] >= 'A' && lowered[escape + 1] <= 'F') {
    lowered[escape + 1] =
        static_cast<char>(lowered[escape + 1] - 'A' + 'a');
  } else {
    lowered[escape + 2] =
        static_cast<char>(lowered[escape + 2] - 'A' + 'a');
  }
  ASSERT_FALSE(decode_manifest(make_manifest("1", replace_field(14, lowered)),
                               decoded));
  ASSERT_FALSE(decode_manifest(make_manifest("1", replace_field(14, "x == 5")),
                               decoded));
  std::string truncated = fields[14];
  truncated[escape + 2] = ' ';
  ASSERT_FALSE(decode_manifest(make_manifest("1", replace_field(14, truncated)),
                               decoded));

  // Non-canonical counts and a trailing separator on an empty record list.
  ASSERT_FALSE(decode_manifest(make_manifest("+1", record), decoded));
  ASSERT_FALSE(decode_manifest(make_manifest("01", record), decoded));
  ASSERT_FALSE(decode_manifest(make_manifest("1 ", record), decoded));
  ASSERT_FALSE(decode_manifest(make_manifest("1x", record), decoded));

  // A zero count is encoded without a trailing separator and remains valid.
  std::vector<Obligation> empty;
  const std::string empty_manifest = make_manifest("0", "");
  ASSERT_TRUE(decode_manifest(empty_manifest, empty));
  ASSERT_TRUE(empty.empty());
  ASSERT_FALSE(decode_manifest(empty_manifest + ";", empty));
}

TEST(NveVerificationIR, CompareManifestsReportsMissingExtraChanged) {
  FunctionVerification one;
  one.function_symbol = "main";
  one.obligations.push_back(make_obligation(1, ProofState::Proven, "x == 5"));
  const std::string expected = encode_manifest({one});

  std::string difference;
  ASSERT_TRUE(compare_manifests(expected, expected, difference));
  ASSERT_TRUE(difference.empty());

  ASSERT_FALSE(compare_manifests(expected, "", difference));
  ASSERT_TRUE(difference.find("missing") != std::string::npos);

  FunctionVerification two = one;
  two.obligations.push_back(make_obligation(2, ProofState::Proven, "y == 7"));
  ASSERT_FALSE(compare_manifests(expected, encode_manifest({two}), difference));
  ASSERT_TRUE(difference.find("extra") != std::string::npos);
  ASSERT_FALSE(compare_manifests(encode_manifest({two}), expected, difference));
  ASSERT_TRUE(difference.find("disappeared") != std::string::npos);

  FunctionVerification changed = one;
  changed.obligations[0].state = ProofState::Unproven;
  changed.obligations[0].failure_category = "insufficient_information";
  ASSERT_FALSE(compare_manifests(expected, encode_manifest({changed}),
                                 difference));
  ASSERT_TRUE(difference.find("changed") != std::string::npos);

  // A manifest that looks structurally valid but fails its digest is reported
  // as malformed rather than silently accepted.
  std::string corrupt = expected;
  corrupt[corrupt.size() - 1] =
      corrupt[corrupt.size() - 1] == '1' ? '0' : '1';
  ASSERT_FALSE(compare_manifests(expected, corrupt, difference));
  ASSERT_TRUE(difference.find("digest") != std::string::npos);
}

TEST(NveVerificationIR, PercentEncodingProtectsDelimiters) {
  ASSERT_EQ(percent_decode("a%7Cb%3Bc%0Ad"), "a|b;c\nd");
  ASSERT_EQ(percent_decode("x%2Fy%25z"), "x/y%z");
  // Malformed escapes are passed through unchanged.
  ASSERT_EQ(percent_decode("100%"), "100%");
  ASSERT_EQ(percent_decode("%ZZ"), "%ZZ");
}

TEST(NveVerificationIR, SummaryCountsEachState) {
  FunctionVerification verification;
  verification.function_symbol = "main";
  verification.obligations.push_back(
      make_obligation(1, ProofState::Proven, "a"));
  verification.obligations.push_back(
      make_obligation(2, ProofState::Proven, "b"));
  verification.obligations.push_back(
      make_obligation(3, ProofState::Contradicted, "c"));
  verification.obligations.push_back(
      make_obligation(4, ProofState::Unproven, "d"));
  verification.obligations.push_back(
      make_obligation(5, ProofState::Unsupported, "e"));

  const VerificationSummary summary = summarize_verifications({verification});
  ASSERT_EQ(summary.total, 5u);
  ASSERT_EQ(summary.proven, 2u);
  ASSERT_EQ(summary.contradicted, 1u);
  ASSERT_EQ(summary.unproven, 1u);
  ASSERT_EQ(summary.unsupported, 1u);
}

// ----------------------------------------------------------- static verifier

TEST(NveStaticVerifier, ProvenObligationRecordedInProgram) {
  VerifiedProgram result;
  check_program(result, wrap_main("  int x = 5;\n  verify { assert x == 5; }"));
  ASSERT_FALSE(result.diag.has_errors());
  ASSERT_TRUE(result.checked);
  ASSERT_EQ(result.program->verifications().size(), 1u);
  const FunctionVerification& verification =
      result.program->verifications().front();
  ASSERT_EQ(verification.function_symbol, "main");
  ASSERT_EQ(verification.obligations.size(), 1u);
  const Obligation& obligation = verification.obligations.front();
  ASSERT_TRUE(obligation.state == ProofState::Proven);
  ASSERT_TRUE(obligation.kind == ObligationKind::Assert);
  ASSERT_EQ(obligation.id, 1u);
  ASSERT_EQ(obligation.source_text, "x == 5");
  ASSERT_EQ(obligation.type_info, "bool");
  ASSERT_EQ(obligation.control_flow_context, "entry");
  ASSERT_TRUE(obligation.failure_category.empty());
  ASSERT_TRUE(obligation.reachable);
  ASSERT_FALSE(obligation.rule.empty());
}

TEST(NveStaticVerifier, MultipleClausesKeepStableIdsAndKinds) {
  VerifiedProgram result;
  check_program(result, wrap_main(
                           "  int x = 5;\n"
                           "  verify { require x > 0; assert x == 5; }"));
  ASSERT_FALSE(result.diag.has_errors());
  ASSERT_EQ(result.program->verifications().size(), 1u);
  const FunctionVerification& verification =
      result.program->verifications().front();
  ASSERT_EQ(verification.obligations.size(), 2u);
  ASSERT_EQ(verification.obligations[0].id, 1u);
  ASSERT_TRUE(verification.obligations[0].kind == ObligationKind::Require);
  ASSERT_EQ(verification.obligations[0].source_text, "x > 0");
  ASSERT_EQ(verification.obligations[1].id, 2u);
  ASSERT_TRUE(verification.obligations[1].kind == ObligationKind::Assert);
  ASSERT_EQ(verification.obligations[1].source_text, "x == 5");
}

TEST(NveStaticVerifier, ContractMetadataCarriesIdentityScopeTrust) {
  auto check_once = [](VerifiedProgram& result) {
    check_program(result, wrap_main(
                             "  int x = 5;\n"
                             "  verify { require x > 0; assert x == 5; }"));
    ASSERT_FALSE(result.diag.has_errors());
  };
  VerifiedProgram first;
  check_once(first);
  VerifiedProgram second;
  check_once(second);
  const Obligation& a = first.program->verifications().front().obligations[0];
  const Obligation& b = second.program->verifications().front().obligations[0];
  ASSERT_EQ(a.contract_id, b.contract_id);
  ASSERT_EQ(a.contract_id.rfind("nve-", 0), 0u);
  ASSERT_EQ(a.contract_id.size(), 20u);
  ASSERT_EQ(a.contract_scope, "function");
  ASSERT_EQ(a.trust, TrustClassification::Verified);
  ASSERT_FALSE(a.rule.empty());
}

TEST(NveVerificationIR, AssumedPreconditionIsNotAProofOrFailure) {
  Obligation assumed;
  assumed.kind = ObligationKind::Require;
  assumed.state = ProofState::Unproven;
  assumed.trust = TrustClassification::Assumed;
  ASSERT_FALSE(obligation_failed(assumed));
  assumed.trust = TrustClassification::Verified;
  ASSERT_TRUE(obligation_failed(assumed));
  assumed.state = ProofState::Contradicted;
  assumed.trust = TrustClassification::Assumed;
  ASSERT_TRUE(obligation_failed(assumed));
  // Rejection obligations never get the assumed-precondition exemption.
  Obligation assumed_reject;
  assumed_reject.kind = ObligationKind::Reject;
  assumed_reject.state = ProofState::Unproven;
  assumed_reject.trust = TrustClassification::Assumed;
  ASSERT_TRUE(obligation_failed(assumed_reject));
}

TEST(NveStaticVerifier, ContradictedObligationReportsNRQ3051) {
  VerifiedProgram result;
  check_program(result, wrap_main("  int x = 5;\n  verify { assert x == 6; }"));
  ASSERT_TRUE(result.diag.has_errors());
  const Diagnostic* diagnostic =
      find_diagnostic(result.diag, diag::kVerifyContradicted);
  ASSERT_TRUE(diagnostic != nullptr);
  ASSERT_TRUE(diagnostic->message.find("contradicted") != std::string::npos);
  ASSERT_TRUE(diagnostic_message_contains(result.diag, diag::kVerifyContradicted,
                                          "x == 6"));
  ASSERT_TRUE(diagnostic_help_contains(result.diag, diag::kVerifyContradicted,
                                       "proof status: contradicted"));
  ASSERT_TRUE(diagnostic_help_contains(result.diag, diag::kVerifyContradicted,
                                       "failure category: contradicted"));
  ASSERT_TRUE(diagnostic_help_contains(result.diag, diag::kVerifyContradicted,
                                       "inferred: x = 5"));
  ASSERT_FALSE(diagnostic->suggestion.empty());
  const Obligation& obligation =
      result.program->verifications().front().obligations.front();
  ASSERT_TRUE(obligation.state == ProofState::Contradicted);
  ASSERT_EQ(obligation.failure_category, "contradicted");
  ASSERT_FALSE(obligation.explanation.empty());
  ASSERT_FALSE(obligation.guidance.empty());
  ASSERT_FALSE(obligation.inferred.empty());
}

TEST(NveStaticVerifier, TopLevelPreconditionIsAssumedNotProven) {
  VerifiedProgram result;
  check_program(result,
                "int function positive(int x) {\n"
                "  verify { require x > 0; }\n"
                "  return x;\n"
                "}\n" +
                    wrap_main("  return positive(1);"));
  ASSERT_FALSE(result.diag.has_errors());
  const FunctionVerification* verification =
      result.program->verification_for("positive");
  ASSERT_TRUE(verification != nullptr);
  ASSERT_EQ(verification->obligations.size(), 1u);
  const Obligation& obligation = verification->obligations.front();
  ASSERT_TRUE(obligation.state == ProofState::Unproven);
  ASSERT_EQ(obligation.failure_category, "assumed_precondition");
  ASSERT_EQ(obligation.rule, "precondition_assumed");
  ASSERT_TRUE(obligation.trust == TrustClassification::Assumed);
  ASSERT_EQ(obligation.contract_scope, "function");
}

TEST(NveStaticVerifier, UnsupportedExternCallDirectAndThroughVariable) {
  {
    VerifiedProgram result;
    check_program(result,
                  "extern int function external(int x);\n" +
                      wrap_main("  verify { assert external(5) == 5; }"));
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyUnsupported) !=
                nullptr);
    ASSERT_TRUE(diagnostic_help_contains(result.diag, diag::kVerifyUnsupported,
                                         "proof status: unsupported"));
    ASSERT_TRUE(diagnostic_help_contains(result.diag, diag::kVerifyUnsupported,
                                         "failure category: unverified_call"));
    const Obligation& obligation =
        result.program->verifications().front().obligations.front();
    ASSERT_TRUE(obligation.state == ProofState::Unsupported);
    ASSERT_EQ(obligation.failure_category, "unverified_call");
  }
  {
    VerifiedProgram result;
    check_program(result,
                  "extern int function external(int x);\n" +
                      wrap_main("  int y = external(5);\n"
                                "  verify { assert y == 5; }"));
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyUnsupported) !=
                nullptr);
    // The unsupported origin of `y` survives assignment instead of degrading
    // into a plain unproven obligation.
    ASSERT_FALSE(find_diagnostic(result.diag, diag::kVerifyUnproven) != nullptr);
    ASSERT_TRUE(diagnostic_help_contains(result.diag, diag::kVerifyUnsupported,
                                         "failure category: unverified_call"));
  }
}

TEST(NveStaticVerifier, UnsupportedPointerDereferenceAndIndex) {
  {
    VerifiedProgram result;
    check_program(result, wrap_main("  var x = 5;\n"
                                    "  ptr int p = &x;\n"
                                    "  verify { assert *p == 5; }"));
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyUnsupported) !=
                nullptr);
    ASSERT_TRUE(diagnostic_help_contains(result.diag, diag::kVerifyUnsupported,
                                         "failure category: unsupported_expression"));
  }
  {
    VerifiedProgram result;
    check_program(result, wrap_main("  int[3] arr = [1, 2, 3];\n"
                                    "  verify { assert arr[0] == 1; }"));
    ASSERT_FALSE(result.diag.has_errors());
  }
}

TEST(NveStaticVerifier, DivisionByZeroCategory) {
  VerifiedProgram result;
  check_program(result, wrap_main("  int x = 5;\n"
                                  "  int y = 0;\n"
                                  "  verify { assert x / y == 0; }"));
  ASSERT_TRUE(result.diag.has_errors());
  ASSERT_TRUE(diagnostic_help_contains(result.diag, diag::kVerifyUnproven,
                                       "failure category: division_by_zero"));
  const Obligation& obligation =
      result.program->verifications().front().obligations.front();
  ASSERT_TRUE(obligation.state == ProofState::Unproven);
  ASSERT_EQ(obligation.failure_category, "division_by_zero");
}

TEST(NveStaticVerifier, OverflowCategorySignedAndUnsigned) {
  {
    VerifiedProgram result;
    check_program(result, wrap_main(
                             "  int x = 9223372036854775807;\n"
                             "  verify { assert x + 1 > 0; }"));
    ASSERT_TRUE(result.diag.has_errors());
    ASSERT_TRUE(diagnostic_help_contains(result.diag, diag::kVerifyUnproven,
                                         "failure category: overflow"));
  }
  {
    VerifiedProgram result;
    check_program(result,
                  wrap_main("  uint64 x = 18446744073709551615u64;\n"
                            "  verify { assert x + 1u64 > 0u64; }"));
    ASSERT_TRUE(result.diag.has_errors());
    ASSERT_TRUE(diagnostic_help_contains(result.diag, diag::kVerifyUnproven,
                                         "failure category: overflow"));
  }
}

TEST(NveStaticVerifier, SignedMinimumAndUnsignedBoundsAreExact) {
  {
    VerifiedProgram result;
    check_program(result,
                  wrap_main("  int x = -9223372036854775807 - 1;\n"
                            "  verify { assert x < 0; }\n"
                            "  verify { assert x == (-9223372036854775807 - 1); }"));
    ASSERT_FALSE(result.diag.has_errors());
  }
  {
    VerifiedProgram result;
    check_program(result,
                  wrap_main("  uint64 x = 18446744073709551615u64;\n"
                            "  verify { assert x >= 0u64; }"));
    ASSERT_FALSE(result.diag.has_errors());
  }
  {
    VerifiedProgram result;
    check_program(result, wrap_main("  uint64 x = 18446744073709551615u64;\n"
                                    "  verify { assert x < 0u64; }"));
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyContradicted) !=
                nullptr);
  }
}

TEST(NveStaticVerifier, BranchRefinementAndElseEdge) {
  VerifiedProgram result;
  check_program(result, wrap_main(
                           "  int n = 5;\n"
                           "  if (n > 0) {\n"
                           "    verify { assert n > 0; }\n"
                           "  } else {\n"
                           "    verify { assert n <= 0; }\n"
                           "  }"));
  ASSERT_FALSE(result.diag.has_errors());
  const FunctionVerification& verification =
      result.program->verifications().front();
  ASSERT_EQ(verification.obligations.size(), 2u);
  ASSERT_TRUE(verification.obligations[0].control_flow_context.find(
                  "if-then") != std::string::npos);
  ASSERT_TRUE(verification.obligations[1].control_flow_context.find(
                  "if-else") != std::string::npos);
}

TEST(NveStaticVerifier, BranchRefinementWithBooleanOperators) {
  VerifiedProgram result;
  check_program(result, wrap_main(
                           "  int n = 5;\n"
                           "  if (n > 0 && n < 10) {\n"
                           "    verify { assert n < 10; }\n"
                           "  }\n"
                           "  if (!(n > 0)) {\n"
                           "    verify { assert n <= 0; }\n"
                           "  } else {\n"
                           "    verify { assert n > 0; }\n"
                           "  }"));
  ASSERT_FALSE(result.diag.has_errors());
  ASSERT_EQ(result.program->verifications().front().obligations.size(), 3u);
}

TEST(NveStaticVerifier, UnreachableBranchIsVacuousButRecorded) {
  VerifiedProgram result;
  check_program(result, wrap_main("  int n = 5;\n"
                                  "  if (n < 0) {\n"
                                  "    verify { assert n > 100; }\n"
                                  "  }"));
  ASSERT_FALSE(result.diag.has_errors());
  ASSERT_EQ(result.program->verifications().size(), 1u);
  const Obligation& obligation =
      result.program->verifications().front().obligations.front();
  ASSERT_TRUE(obligation.state == ProofState::Proven);
  ASSERT_FALSE(obligation.reachable);
}

TEST(NveStaticVerifier, MutationInvalidatesEarlierProof) {
  {
    VerifiedProgram result;
    check_program(result, wrap_main(
                             "  var n = 5;\n"
                             "  verify { assert n > 0; }\n"
                             "  n = -1;\n"
                             "  verify { assert n > 0; }"));
    ASSERT_TRUE(result.diag.has_errors());
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyContradicted) !=
                nullptr);
    const FunctionVerification& verification =
        result.program->verifications().front();
    ASSERT_EQ(verification.obligations.size(), 2u);
    ASSERT_TRUE(verification.obligations[0].state == ProofState::Proven);
    ASSERT_TRUE(verification.obligations[1].state == ProofState::Contradicted);
  }
  {
    VerifiedProgram result;
    check_program(result, wrap_main(
                             "  var n = 5;\n"
                             "  n = 10;\n"
                             "  verify { assert n == 10; }"));
    ASSERT_FALSE(result.diag.has_errors());
  }
}

TEST(NveStaticVerifier, BranchMergeJoinsValues) {
  {
    VerifiedProgram result;
    check_program(result,
                  "int function pick(int c) {\n"
                  "  var n = 0;\n"
                  "  if (c > 0) { n = 5; } else { n = 5; }\n"
                  "  verify { assert n == 5; }\n"
                  "  return n;\n"
                  "}\n" +
                      wrap_main("  return pick(1);"));
    ASSERT_FALSE(result.diag.has_errors());
  }
  {
    VerifiedProgram result;
    check_program(result,
                  "int function pick(int c) {\n"
                  "  var n = 0;\n"
                  "  if (c > 0) { n = 5; } else { n = -5; }\n"
                  "  verify { assert n == 5; }\n"
                  "  return n;\n"
                  "}\n" +
                      wrap_main("  return pick(1);"));
    ASSERT_TRUE(result.diag.has_errors());
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyUnproven) != nullptr);
  }
}

TEST(NveStaticVerifier, EarlyReturnRefinesReachablePath) {
  VerifiedProgram result;
  check_program(result,
                "int function f(int x) {\n"
                "  if (x < 0) {\n"
                "    return -1;\n"
                "  }\n"
                "  verify { assert x >= 0; }\n"
                "  return x;\n"
                "}\n" +
                    wrap_main("  return f(5);"));
  ASSERT_FALSE(result.diag.has_errors());
  ASSERT_TRUE(result.program->verification_for("f") != nullptr);
}

TEST(NveStaticVerifier, LoopGuardRefinesBodyAndBreakRefinesExit) {
  {
    VerifiedProgram result;
    check_program(result, wrap_main(
                             "  var n = 5;\n"
                             "  while (n > 0) {\n"
                             "    verify { assert n > 0; }\n"
                             "    n = n - 1;\n"
                             "  }"));
    ASSERT_FALSE(result.diag.has_errors());
    const Obligation& obligation =
        result.program->verifications().front().obligations.front();
    ASSERT_TRUE(obligation.control_flow_context.find("while-body") !=
                std::string::npos);
  }
  {
    VerifiedProgram result;
    check_program(result, wrap_main(
                             "  var n = 5;\n"
                             "  while (true) {\n"
                             "    n = -1;\n"
                             "    break;\n"
                             "  }\n"
                             "  verify { assert n == -1; }"));
    ASSERT_FALSE(result.diag.has_errors());
  }
  {
    VerifiedProgram result;
    check_program(result, wrap_main(
                             "  var n = 5;\n"
                             "  while (n > 0) {\n"
                             "    n = n - 1;\n"
                             "  }\n"
                             "  verify { assert n == 0; }"));
    ASSERT_FALSE(result.diag.has_errors());
  }
}

TEST(NveStaticVerifier, LoopWithoutInvariantIsUnprovenNotAssumed) {
  {
    VerifiedProgram result;
    check_program(result, wrap_main(
                             "  var i = 0;\n"
                             "  while (i < 10) {\n"
                             "    verify { assert i >= 0; }\n"
                             "    i = i + 1;\n"
                             "  }"));
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyUnproven) != nullptr);
  }
  {
    VerifiedProgram result;
    check_program(result, wrap_main(
                             "  var sum = 0;\n"
                             "  for (var i = 0; i < 3; i += 1) {\n"
                             "    sum += i;\n"
                             "  }\n"
                             "  verify { assert sum == 3; }"));
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyUnproven) != nullptr);
  }
}

TEST(NveStaticVerifier, PureFunctionSummaryProvesCallResults) {
  {
    VerifiedProgram result;
    check_program(result,
                  "int function double_it(int x) {\n"
                  "  return x * 2;\n"
                  "}\n" +
                      wrap_main("  int n = 5;\n"
                                "  int y = double_it(n);\n"
                                "  verify { assert y == 10; }"));
    ASSERT_FALSE(result.diag.has_errors());
  }
  {
    VerifiedProgram result;
    check_program(result,
                  "int function add(int a, int b) {\n"
                  "  return a + b;\n"
                  "}\n" +
                      wrap_main("  verify { assert add(2, 3) == 5; }"));
    ASSERT_FALSE(result.diag.has_errors());
  }
  {
    VerifiedProgram result;
    check_program(result,
                  "int function opaque(int x) {\n"
                  "  return x + 1;\n"
                  "}\n" +
                      wrap_main("  int y = opaque(5);\n"
                                "  verify { assert y == 7; }"));
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyContradicted) !=
                nullptr);
    ASSERT_TRUE(diagnostic_help_contains(result.diag, diag::kVerifyContradicted,
                                         "inferred: y = 6"));
  }
}

TEST(NveStaticVerifier, ImpureFunctionIsNotSummarized) {
  VerifiedProgram result;
  check_program(result,
                "int function noisy(int x) {\n"
                "  print(x);\n"
                "  return x;\n"
                "}\n" +
                    wrap_main("  verify { assert noisy(5) == 5; }"));
  ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyUnsupported) != nullptr);
  ASSERT_TRUE(diagnostic_help_contains(result.diag, diag::kVerifyUnsupported,
                                       "failure category: unverified_call"));
}

TEST(NveStaticVerifier, StringLiteralLengthAndStringVariable) {
  {
    VerifiedProgram result;
    check_program(result, wrap_main("  verify { assert \"hello\".length == 5; }"));
    ASSERT_FALSE(result.diag.has_errors());
  }
  {
    VerifiedProgram result;
    check_program(result, wrap_main("  string s = \"hello\";\n"
                                    "  verify { assert s.length == 5; }"));
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyUnproven) != nullptr);
  }
}

TEST(NveStaticVerifier, NonBooleanConditionIsInvalidContext) {
  VerifiedProgram result;
  check_program(result, wrap_main("  int n = 5;\n  verify { assert n; }"));
  ASSERT_TRUE(result.diag.has_errors());
  ASSERT_TRUE(diagnostic_message_contains(result.diag, diag::kInvalidVerifyContext,
                                          "must be 'bool'"));
}

TEST(NveStaticVerifier, VerifyOutsideRuntimeFunctionIsRejected) {
  {
    VerifiedProgram result;
    check_program(result,
                  "comptime int function f(int n) {\n"
                  "  verify { assert n > 0; }\n"
                  "  return n;\n"
                  "}\n" +
                      wrap_main("  return f(1);"));
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kInvalidVerifyContext) !=
                nullptr);
  }
  {
    VerifiedProgram result;
    result.program = parse_source(
        "async int function f(int n) {\n"
        "  verify { assert n > 0; }\n"
        "  return n;\n"
        "}\n"
        "int function main() { return 0; }\n",
        result.diag);
    ASSERT_TRUE(result.diag.has_errors());
    const Diagnostic* diagnostic =
        find_diagnostic(result.diag, diag::kInvalidVerifyContext);
    ASSERT_TRUE(diagnostic != nullptr);
    ASSERT_TRUE(diagnostic->message.find("async") != std::string::npos);
    // The coroutine transform must not also bury the report under unsupported
    // async-rewrite diagnostics.
    ASSERT_FALSE(find_diagnostic(result.diag, diag::kAsyncUnsupported) != nullptr);
  }
}

TEST(NveStaticVerifier, UnsupportedClausesUseSingleNRQ2022) {
  struct Case {
    std::string clause;
    std::string expected;
  };
  const std::vector<Case> cases = {
      {"verify { assume n > 0; }", "assume"},
  };
  for (const Case& entry : cases) {
    VerifiedProgram result;
    result.program = parse_source(
        wrap_main("  int n = 5;\n  " + entry.clause), result.diag);
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kUnsupportedVerifyMode) !=
                nullptr);
    ASSERT_TRUE(diagnostic_message_contains(result.diag,
                                            diag::kUnsupportedVerifyMode,
                                            entry.expected));
    ASSERT_FALSE(find_diagnostic(result.diag, diag::kExpectedToken) != nullptr);
  }

  // Runtime and hybrid modes parse and are covered by the runtime enforcement
  // tests below; only unsupported clauses remain NRQ2022.
}

TEST(NveStaticVerifier, MalformedVerifyBlocksUseNRQ2021) {
  const std::vector<std::string> snippets = {
      "verify { }",
      "verify { assert n > 0 }",
      "verify { require ; }",
      "verify { assert n > 0; n = 1; }",
  };
  for (const std::string& snippet : snippets) {
    VerifiedProgram result;
    result.program = parse_source(
        wrap_main("  int n = 5;\n  " + snippet), result.diag);
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kInvalidVerifySyntax) !=
                nullptr);
  }
}

TEST(NveStaticVerifier, VerifyStaysContextualKeyword) {
  VerifiedProgram result;
  check_program(result, wrap_main("  int verify = 3;\n  return verify;"));
  ASSERT_FALSE(result.diag.has_errors());
  ASSERT_TRUE(result.checked);
}

// ---------------------------------------------------- contract verification

TEST(NveContractVerification, PostconditionProvenOnEveryReturnPath) {
  VerifiedProgram result;
  check_program(result,
                "int function f(int which) {\n"
                "  verify { ensure result >= 0; }\n"
                "  if (which == 0) { return 0; }\n"
                "  return 1;\n"
                "}\n" +
                    wrap_main("  return f(1);"));
  ASSERT_FALSE(result.diag.has_errors());
  const FunctionVerification* verification =
      result.program->verification_for("f");
  ASSERT_TRUE(verification != nullptr);
  ASSERT_EQ(verification->obligations.size(), 1u);
  const Obligation& obligation = verification->obligations.front();
  ASSERT_TRUE(obligation.kind == ObligationKind::Ensure);
  ASSERT_TRUE(obligation.state == ProofState::Proven);
  ASSERT_EQ(obligation.contract_scope, "function");
  ASSERT_FALSE(obligation.contract_id.empty());
  ASSERT_TRUE(obligation.trust == TrustClassification::Verified);
  ASSERT_EQ(obligation.id, 1u);
}

TEST(NveContractVerification, PostconditionContradictedOnOneReturnPath) {
  VerifiedProgram result;
  check_program(result,
                "int function f(int which) {\n"
                "  verify { ensure result == 1; }\n"
                "  if (which == 0) { return 0; }\n"
                "  return 1;\n"
                "}\n" +
                    wrap_main("  return f(1);"));
  ASSERT_TRUE(result.diag.has_errors());
  ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyContradicted) !=
              nullptr);
  ASSERT_TRUE(diagnostic_help_contains(result.diag, diag::kVerifyContradicted,
                                       "failure category: contradicted"));
  const FunctionVerification* verification =
      result.program->verification_for("f");
  ASSERT_TRUE(verification != nullptr);
  ASSERT_EQ(verification->obligations.size(), 1u);
  ASSERT_TRUE(verification->obligations.front().state ==
              ProofState::Contradicted);
}

TEST(NveContractVerification, PostconditionUsesOldAndPropagatesTrust) {
  VerifiedProgram result;
  check_program(result,
                "int function bump(int x) {\n"
                "  verify { require x == 5; ensure result == 6 && old(x) == 5; }\n"
                "  x = 6;\n"
                "  return x;\n"
                "}\n" +
                    wrap_main("  return bump(5);"));
  ASSERT_FALSE(result.diag.has_errors());
  const FunctionVerification* verification =
      result.program->verification_for("bump");
  ASSERT_TRUE(verification != nullptr);
  ASSERT_EQ(verification->obligations.size(), 2u);
  const Obligation& precondition = verification->obligations[0];
  const Obligation& postcondition = verification->obligations[1];
  ASSERT_EQ(precondition.id, 1u);
  ASSERT_EQ(postcondition.id, 2u);
  ASSERT_TRUE(precondition.kind == ObligationKind::Require);
  ASSERT_TRUE(precondition.state == ProofState::Unproven);
  ASSERT_EQ(precondition.failure_category, "assumed_precondition");
  ASSERT_TRUE(precondition.trust == TrustClassification::Assumed);
  ASSERT_TRUE(postcondition.kind == ObligationKind::Ensure);
  ASSERT_TRUE(postcondition.state == ProofState::Proven);
  // The postcondition depends on the assumed entry precondition, so it is a
  // proof relative to that assumption, never an unconditional proof.
  ASSERT_TRUE(postcondition.trust == TrustClassification::Assumed);
  ASSERT_FALSE(postcondition.dependencies.empty());
}

TEST(NveContractVerification, OldOfStructParameterField) {
  VerifiedProgram result;
  check_program(result,
                "struct Pair { int a; int b; }\n"
                "int function f(Pair p) {\n"
                "  verify { require p.a == 1 && p.b == 2; "
                "ensure result == 4 && old(p.a) == 1 && p.b == 4; }\n"
                "  p.a = 2;\n"
                "  p.b = 4;\n"
                "  return p.b;\n"
                "}\n" +
                    wrap_main("  return f(Pair { a: 1, b: 2 });"));
  ASSERT_FALSE(result.diag.has_errors());
  const FunctionVerification* verification =
      result.program->verification_for("f");
  ASSERT_TRUE(verification != nullptr);
  bool found_postcondition = false;
  for (const Obligation& obligation : verification->obligations) {
    if (obligation.kind == ObligationKind::Ensure) {
      found_postcondition = true;
      ASSERT_TRUE(obligation.state == ProofState::Proven);
    }
  }
  ASSERT_TRUE(found_postcondition);
}

TEST(NveContractVerification, OldOfLocalIsUnsupported) {
  VerifiedProgram result;
  check_program(result,
                "int function f() {\n"
                "  var int x = 5;\n"
                "  verify { ensure old(x) == 5; }\n"
                "  return 0;\n"
                "}\n" +
                    wrap_main("  return f();"));
  ASSERT_TRUE(result.diag.has_errors());
  ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyUnsupported) != nullptr);
  ASSERT_TRUE(diagnostic_help_contains(
      result.diag, diag::kVerifyUnsupported,
      "'old(...)' refers to state that does not exist at function entry"));
  ASSERT_FALSE(find_diagnostic(result.diag, diag::kVerifyContradicted) !=
               nullptr);
}

TEST(NveContractVerification, ObjectInvariantCheckedOnEveryReturn) {
  const std::string ok =
      "class Counter {\n"
      "  int count;\n"
      "  int function get() {\n"
      "    verify { invariant self.count >= 0; }\n"
      "    self.count = 1;\n"
      "    return self.count;\n"
      "  }\n"
      "}\n";
  {
    VerifiedProgram result;
    check_program(result, ok +
        "int function main() { return 0; }\n");
    ASSERT_FALSE(result.diag.has_errors());
    bool found = false;
    for (const FunctionVerification& verification :
         result.program->verifications()) {
      for (const Obligation& obligation : verification.obligations) {
        if (obligation.kind == ObligationKind::Invariant) {
          found = true;
          ASSERT_EQ(obligation.contract_scope, "object");
          ASSERT_TRUE(obligation.state == ProofState::Proven);
        }
      }
    }
    ASSERT_TRUE(found);
  }
  {
    VerifiedProgram result;
    check_program(result,
                  "class Counter {\n"
                  "  int count;\n"
                  "  int function get(int which) {\n"
                  "    verify { invariant self.count >= 0; }\n"
                  "    if (which == 0) { self.count = -1; return 0; }\n"
                  "    return 0;\n"
                  "  }\n"
                  "}\n"
                  "int function main() { return 0; }\n");
    ASSERT_TRUE(result.diag.has_errors());
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyContradicted) !=
                nullptr);
  }
}

TEST(NveContractVerification, ScopedInvariantCheckedAtDeclarationAndExit) {
  {
    VerifiedProgram result;
    check_program(result,
                  "int function f() {\n"
                  "  var int x = 0;\n"
                  "  {\n"
                  "    verify { invariant x == 0; }\n"
                  "    x = 0;\n"
                  "  }\n"
                  "  return x;\n"
                  "}\n" +
                      wrap_main("  return f();"));
    ASSERT_FALSE(result.diag.has_errors());
    const FunctionVerification* verification =
        result.program->verification_for("f");
    ASSERT_TRUE(verification != nullptr);
    ASSERT_EQ(verification->obligations.size(), 1u);
    ASSERT_TRUE(verification->obligations.front().kind ==
                ObligationKind::Invariant);
    ASSERT_EQ(verification->obligations.front().contract_scope, "scoped");
    ASSERT_TRUE(verification->obligations.front().state == ProofState::Proven);
  }
  {
    VerifiedProgram result;
    check_program(result,
                  "int function f() {\n"
                  "  var int x = 0;\n"
                  "  {\n"
                  "    verify { invariant x == 0; }\n"
                  "    x = 1;\n"
                  "  }\n"
                  "  return x;\n"
                  "}\n" +
                      wrap_main("  return f();"));
    ASSERT_TRUE(result.diag.has_errors());
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyContradicted) !=
                nullptr);
    const FunctionVerification* verification =
        result.program->verification_for("f");
    ASSERT_TRUE(verification != nullptr);
    ASSERT_EQ(verification->obligations.size(), 1u);
    ASSERT_EQ(verification->obligations.front().contract_scope, "scoped");
    ASSERT_TRUE(verification->obligations.front().state ==
                ProofState::Contradicted);
  }
  {
    VerifiedProgram result;
    check_program(result,
                  "int function f() {\n"
                  "  var int x = 1;\n"
                  "  {\n"
                  "    verify { invariant x == 0; }\n"
                  "    x = 0;\n"
                  "  }\n"
                  "  return x;\n"
                  "}\n" +
                      wrap_main("  return f();"));
    ASSERT_TRUE(result.diag.has_errors());
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyContradicted) !=
                nullptr);
  }
}

TEST(NveContractVerification, LoopInvariantBasePreservationAndBreak) {
  {
    VerifiedProgram result;
    check_program(result,
                  "int function f() {\n"
                  "  var int i = 0;\n"
                  "  while (i < 3) {\n"
                  "    verify { invariant i >= 0 && i <= 3; }\n"
                  "    i = i + 1;\n"
                  "  }\n"
                  "  return i;\n"
                  "}\n" +
                      wrap_main("  return f();"));
    ASSERT_FALSE(result.diag.has_errors());
    const FunctionVerification* verification =
        result.program->verification_for("f");
    ASSERT_TRUE(verification != nullptr);
    ASSERT_EQ(verification->obligations.size(), 1u);
    ASSERT_TRUE(verification->obligations.front().kind ==
                ObligationKind::Invariant);
    ASSERT_EQ(verification->obligations.front().contract_scope, "loop");
    ASSERT_TRUE(verification->obligations.front().state == ProofState::Proven);
  }
  {
    VerifiedProgram result;
    check_program(result,
                  "int function f() {\n"
                  "  var int i = -1;\n"
                  "  while (i < 3) {\n"
                  "    verify { invariant i >= 0; }\n"
                  "    i = i + 1;\n"
                  "  }\n"
                  "  return i;\n"
                  "}\n" +
                      wrap_main("  return f();"));
    ASSERT_TRUE(result.diag.has_errors());
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyContradicted) !=
                nullptr);
  }
  {
    VerifiedProgram result;
    check_program(result,
                  "int function f() {\n"
                  "  var int i = 0;\n"
                  "  while (i < 3) {\n"
                  "    verify { invariant i == 0; }\n"
                  "    i = i + 1;\n"
                  "  }\n"
                  "  return i;\n"
                  "}\n" +
                      wrap_main("  return f();"));
    ASSERT_TRUE(result.diag.has_errors());
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyContradicted) !=
                nullptr);
  }
  {
    VerifiedProgram result;
    check_program(result,
                  "int function f() {\n"
                  "  var int i = 0;\n"
                  "  while (i < 3) {\n"
                  "    verify { invariant i >= 0 && i <= 3; }\n"
                  "    if (i == 1) { i = 5; break; }\n"
                  "    i = i + 1;\n"
                  "  }\n"
                  "  return i;\n"
                  "}\n" +
                      wrap_main("  return f();"));
    ASSERT_TRUE(result.diag.has_errors());
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyContradicted) !=
                nullptr);
    const FunctionVerification* verification =
        result.program->verification_for("f");
    ASSERT_TRUE(verification != nullptr);
    ASSERT_EQ(verification->obligations.size(), 1u);
    ASSERT_TRUE(verification->obligations.front().state ==
                ProofState::Contradicted);
  }
}

TEST(NveContractVerification, UnsupportedControlFlowMakesPostconditionUnsupported) {
  VerifiedProgram result;
  check_program(result,
                "int function f(int n) {\n"
                "  verify { ensure result == 0; }\n"
                "  switch (n) {\n"
                "    case 0: { return 0; }\n"
                "    default: { return 1; }\n"
                "  }\n"
                "}\n" +
                    wrap_main("  return f(0);"));
  ASSERT_TRUE(result.diag.has_errors());
  ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyUnsupported) != nullptr);
  ASSERT_FALSE(find_diagnostic(result.diag, diag::kVerifyContradicted) !=
               nullptr);
  const FunctionVerification* verification =
      result.program->verification_for("f");
  ASSERT_TRUE(verification != nullptr);
  ASSERT_EQ(verification->obligations.size(), 1u);
  ASSERT_TRUE(verification->obligations.front().kind == ObligationKind::Ensure);
  ASSERT_TRUE(verification->obligations.front().state ==
              ProofState::Unsupported);
}

TEST(NveContractVerification, AssumedPreconditionPropagatesTrustToDependentProof) {
  VerifiedProgram result;
  check_program(result,
                "int function f(int x) {\n"
                "  verify { require x > 0; assert x > 0; }\n"
                "  return x;\n"
                "}\n" +
                    wrap_main("  return f(1);"));
  ASSERT_FALSE(result.diag.has_errors());
  const FunctionVerification* verification =
      result.program->verification_for("f");
  ASSERT_TRUE(verification != nullptr);
  ASSERT_EQ(verification->obligations.size(), 2u);
  const Obligation& precondition = verification->obligations[0];
  const Obligation& assertion = verification->obligations[1];
  ASSERT_TRUE(precondition.trust == TrustClassification::Assumed);
  ASSERT_TRUE(assertion.state == ProofState::Proven);
  ASSERT_TRUE(assertion.trust == TrustClassification::Assumed);
  bool depends = false;
  for (std::uint64_t id : assertion.dependencies)
    if (id == precondition.id) depends = true;
  ASSERT_TRUE(depends);
}

TEST(NveContractVerification, OrdinaryFunctionRecordsNoContractObligations) {
  VerifiedProgram result;
  check_program(result,
                "int function add(int a, int b) { return a + b; }\n" +
                    wrap_main("  return add(1, 2);"));
  ASSERT_FALSE(result.diag.has_errors());
  ASSERT_TRUE(result.program->verification_for("add") == nullptr);
  ASSERT_TRUE(result.program->verification_for("main") == nullptr);
}

TEST(NveContractVerification, DeferredClauseIdsStayInSourceOrder) {
  VerifiedProgram result;
  check_program(result,
                "int function f(int x) {\n"
                "  var int y = 0;\n"
                "  verify { ensure result == y; }\n"
                "  verify { assert x >= 0; }\n"
                "  y = 1;\n"
                "  return y;\n"
                "}\n" +
                    wrap_main("  return f(1);"));
  ASSERT_TRUE(result.diag.has_errors());
  const FunctionVerification* verification =
      result.program->verification_for("f");
  ASSERT_TRUE(verification != nullptr);
  ASSERT_EQ(verification->obligations.size(), 2u);
  // Source order: ensure (id 1) precedes assert (id 2), even though the
  // postcondition is only checked at the return statement.
  ASSERT_EQ(verification->obligations[0].id, 1u);
  ASSERT_TRUE(verification->obligations[0].kind == ObligationKind::Ensure);
  ASSERT_TRUE(verification->obligations[0].state == ProofState::Proven);
  ASSERT_EQ(verification->obligations[1].id, 2u);
  ASSERT_TRUE(verification->obligations[1].kind == ObligationKind::Assert);
  ASSERT_TRUE(verification->obligations[1].state == ProofState::Unproven);
}

TEST(NveContractVerification, CallSitePreconditionProvenAndLinkedToClause) {
  VerifiedProgram result;
  check_program(result,
                "int function foo(int x) {\n"
                "  verify { require x > 0; }\n"
                "  return x;\n"
                "}\n"
                "int function main() {\n"
                "  return foo(5);\n"
                "}\n");
  ASSERT_FALSE(result.diag.has_errors());
  const FunctionVerification* callee = result.program->verification_for("foo");
  const FunctionVerification* caller = result.program->verification_for("main");
  ASSERT_TRUE(callee != nullptr);
  ASSERT_TRUE(caller != nullptr);
  ASSERT_EQ(callee->obligations.size(), 1u);
  ASSERT_EQ(caller->obligations.size(), 1u);
  const Obligation& clause = callee->obligations.front();
  const Obligation& site = caller->obligations.front();
  ASSERT_EQ(site.id, 1u);
  ASSERT_TRUE(site.kind == ObligationKind::Require);
  ASSERT_EQ(site.contract_scope, "call-site");
  ASSERT_TRUE(site.state == ProofState::Proven);
  ASSERT_EQ(site.source_text, "x > 0");
  ASSERT_EQ(site.location.line, 6u);
  ASSERT_EQ(site.location.column, 10u);
  // The call-site obligation carries the callee clause's contract identity.
  ASSERT_EQ(site.contract_id, clause.contract_id);
  ASSERT_FALSE(site.contract_id.empty());
  ASSERT_TRUE(site.trust == TrustClassification::Verified);
}

TEST(NveContractVerification, CallSitePreconditionContradictedAtCaller) {
  VerifiedProgram result;
  check_program(result,
                "int function foo(int x) {\n"
                "  verify { require x > 0; }\n"
                "  return x;\n"
                "}\n"
                "int function main() {\n"
                "  return foo(-1);\n"
                "}\n");
  ASSERT_TRUE(result.diag.has_errors());
  ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyContradicted) !=
              nullptr);
  ASSERT_TRUE(diagnostic_help_contains(
      result.diag, diag::kVerifyContradicted,
      "precondition of 'foo' at this call site"));
  const FunctionVerification* caller = result.program->verification_for("main");
  ASSERT_TRUE(caller != nullptr);
  ASSERT_EQ(caller->obligations.size(), 1u);
  ASSERT_TRUE(caller->obligations.front().state == ProofState::Contradicted);
  ASSERT_EQ(caller->obligations.front().contract_scope, "call-site");
  ASSERT_EQ(caller->obligations.front().location.line, 6u);
}

TEST(NveContractVerification, CallSitePreconditionUnprovenInCaller) {
  VerifiedProgram result;
  check_program(result,
                "int function foo(int x) {\n"
                "  verify { require x > 0; }\n"
                "  return x;\n"
                "}\n"
                "int function caller(int n) {\n"
                "  return foo(n);\n"
                "}\n"
                "int function main() {\n"
                "  return caller(1);\n"
                "}\n");
  ASSERT_TRUE(result.diag.has_errors());
  ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyUnproven) != nullptr);
  ASSERT_TRUE(diagnostic_help_contains(
      result.diag, diag::kVerifyUnproven,
      "precondition of 'foo' at this call site"));
  const FunctionVerification* caller =
      result.program->verification_for("caller");
  ASSERT_TRUE(caller != nullptr);
  ASSERT_EQ(caller->obligations.size(), 1u);
  const Obligation& site = caller->obligations.front();
  ASSERT_TRUE(site.state == ProofState::Unproven);
  ASSERT_EQ(site.failure_category, "insufficient_information");
  ASSERT_EQ(site.contract_scope, "call-site");
  // `caller` has no preconditions of its own, so main records no call-site
  // obligation for its call.
  ASSERT_TRUE(result.program->verification_for("main") == nullptr);
}

TEST(NveContractVerification, CallSiteSkipsCalleeLocalPrecondition) {
  VerifiedProgram result;
  check_program(result,
                "int function foo(int x) {\n"
                "  int k = 5;\n"
                "  verify { require k == 5; }\n"
                "  return x;\n"
                "}\n"
                "int function main() {\n"
                "  return foo(1);\n"
                "}\n");
  ASSERT_FALSE(result.diag.has_errors());
  const FunctionVerification* callee = result.program->verification_for("foo");
  ASSERT_TRUE(callee != nullptr);
  // The local precondition is discharged inside foo and is not a contract over
  // foo's parameters, so the caller records no call-site obligation for it.
  ASSERT_EQ(callee->obligations.size(), 1u);
  ASSERT_TRUE(callee->obligations.front().state == ProofState::Proven);
  ASSERT_EQ(callee->obligations.front().contract_scope, "function");
  ASSERT_TRUE(result.program->verification_for("main") == nullptr);
}

TEST(NveContractVerification, CallSitePreconditionFromCallerAssumptionIsAssumed) {
  VerifiedProgram result;
  check_program(result,
                "int function foo(int x) {\n"
                "  verify { require x > 0; }\n"
                "  return x;\n"
                "}\n"
                "int function caller(int n) {\n"
                "  verify { require n > 0; }\n"
                "  return foo(n);\n"
                "}\n"
                "int function main() {\n"
                "  return caller(1);\n"
                "}\n");
  ASSERT_FALSE(result.diag.has_errors());
  const FunctionVerification* caller =
      result.program->verification_for("caller");
  ASSERT_TRUE(caller != nullptr);
  ASSERT_EQ(caller->obligations.size(), 2u);
  const Obligation& assumption = caller->obligations[0];
  const Obligation& site = caller->obligations[1];
  ASSERT_EQ(assumption.id, 1u);
  ASSERT_TRUE(assumption.trust == TrustClassification::Assumed);
  ASSERT_EQ(site.id, 2u);
  ASSERT_EQ(site.contract_scope, "call-site");
  ASSERT_TRUE(site.state == ProofState::Proven);
  // Proven only relative to the caller's assumed precondition.
  ASSERT_TRUE(site.trust == TrustClassification::Assumed);
  bool depends = false;
  for (std::uint64_t id : site.dependencies)
    if (id == assumption.id) depends = true;
  ASSERT_TRUE(depends);

  // main discharges caller's precondition with a known argument, so its
  // call-site obligation is an unconditional proof.
  const FunctionVerification* main_verification =
      result.program->verification_for("main");
  ASSERT_TRUE(main_verification != nullptr);
  ASSERT_EQ(main_verification->obligations.size(), 1u);
  const Obligation& main_site = main_verification->obligations.front();
  ASSERT_EQ(main_site.contract_scope, "call-site");
  ASSERT_TRUE(main_site.state == ProofState::Proven);
  ASSERT_TRUE(main_site.trust == TrustClassification::Verified);
}

TEST(NveContractVerification, CallSitePreconditionAggregateArgument) {
  {
    VerifiedProgram result;
    check_program(result,
                  "struct Pair { int a; int b; }\n"
                  "int function check(Pair p) {\n"
                  "  verify { require p.a == 1; }\n"
                  "  return p.a;\n"
                  "}\n"
                  "int function main() {\n"
                  "  var Pair q = Pair { a: 1, b: 2 };\n"
                  "  return check(q);\n"
                  "}\n");
    ASSERT_FALSE(result.diag.has_errors());
    const FunctionVerification* caller =
        result.program->verification_for("main");
    ASSERT_TRUE(caller != nullptr);
    ASSERT_EQ(caller->obligations.size(), 1u);
    ASSERT_TRUE(caller->obligations.front().state == ProofState::Proven);
    ASSERT_EQ(caller->obligations.front().contract_scope, "call-site");
  }
  {
    VerifiedProgram result;
    check_program(result,
                  "struct Pair { int a; int b; }\n"
                  "int function check(Pair p) {\n"
                  "  verify { require p.a == 1; }\n"
                  "  return p.a;\n"
                  "}\n"
                  "int function main() {\n"
                  "  return check(Pair { a: 1, b: 2 });\n"
                  "}\n");
    ASSERT_FALSE(result.diag.has_errors());
    const FunctionVerification* caller =
        result.program->verification_for("main");
    ASSERT_TRUE(caller != nullptr);
    ASSERT_EQ(caller->obligations.size(), 1u);
    ASSERT_TRUE(caller->obligations.front().state == ProofState::Proven);
  }
}

TEST(NveContractVerification, CallSitePreconditionDeduplicatedInLoop) {
  VerifiedProgram result;
  check_program(result,
                "int function foo(int x) {\n"
                "  verify { require x > 0; }\n"
                "  return x;\n"
                "}\n"
                "int function caller() {\n"
                "  var int i = 0;\n"
                "  while (i < 3) {\n"
                "    foo(1);\n"
                "    i = i + 1;\n"
                "  }\n"
                "  return i;\n"
                "}\n"
                "int function main() {\n"
                "  return caller();\n"
                "}\n");
  ASSERT_FALSE(result.diag.has_errors());
  const FunctionVerification* caller =
      result.program->verification_for("caller");
  ASSERT_TRUE(caller != nullptr);
  ASSERT_EQ(caller->obligations.size(), 1u);
  ASSERT_EQ(caller->obligations.front().id, 1u);
  ASSERT_EQ(caller->obligations.front().contract_scope, "call-site");
  ASSERT_TRUE(caller->obligations.front().state == ProofState::Proven);
}

TEST(NveContractVerification, SummaryUnusableWhenContractNotProvenForArguments) {
  {
    VerifiedProgram result;
    check_program(result,
                  "int function foo(int x) {\n"
                  "  verify { require x > 0; }\n"
                  "  return x;\n"
                  "}\n"
                  "int function caller(int y) {\n"
                  "  verify { assert foo(y) == y; }\n"
                  "  return y;\n"
                  "}\n"
                  "int function main() { return 0; }\n");
    ASSERT_TRUE(result.diag.has_errors());
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyUnsupported) != nullptr);
    ASSERT_TRUE(diagnostic_help_contains(
        result.diag, diag::kVerifyUnsupported,
        "function precondition is not proven for the summary argument ranges"));
    const FunctionVerification* caller =
        result.program->verification_for("caller");
    ASSERT_TRUE(caller != nullptr);
    ASSERT_EQ(caller->obligations.size(), 1u);
    ASSERT_TRUE(caller->obligations.front().state == ProofState::Unsupported);
  }
  {
    VerifiedProgram result;
    check_program(result,
                  "int function f(int x) {\n"
                  "  verify { require x > 0; ensure result > 10; }\n"
                  "  return x;\n"
                  "}\n"
                  "int function caller(int y) {\n"
                  "  verify { assert f(5) == 5; }\n"
                  "  return y;\n"
                  "}\n"
                  "int function main() { return 0; }\n");
    ASSERT_TRUE(result.diag.has_errors());
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyUnsupported) != nullptr);
    ASSERT_TRUE(diagnostic_help_contains(
        result.diag, diag::kVerifyUnsupported,
        "contract is not proven on every return of the summary"));
  }
}

TEST(NveTirIntegrity, CallSiteObligationsSurviveLowering) {
  DiagnosticEngine diag;
  auto program = parse_source(
      "int function foo(int x) {\n"
      "  verify { require x > 0; }\n"
      "  return x;\n"
      "}\n"
      "int function caller(int n) {\n"
      "  if (n > 0) { return foo(n); }\n"
      "  return 0;\n"
      "}\n"
      "int function main() { return caller(1); }\n",
      diag);
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*program));
  ASSERT_FALSE(diag.has_errors());

  TirBuilder builder(diag);
  auto module = builder.lower(*program);
  ASSERT_TRUE(module != nullptr);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_TRUE(verify_tir_module(*module, diag));
  ASSERT_FALSE(diag.has_errors());

  tir::Function* caller_function = nullptr;
  tir::Function* foo_function = nullptr;
  for (auto& function : module->functions()) {
    if (!function) continue;
    if (function->name() == "caller") caller_function = function.get();
    if (function->name() == "foo") foo_function = function.get();
  }
  ASSERT_TRUE(caller_function != nullptr);
  ASSERT_TRUE(foo_function != nullptr);
  ASSERT_TRUE(caller_function->verification() != nullptr);
  ASSERT_EQ(caller_function->verification()->obligations.size(), 1u);
  const nve::Obligation& site =
      caller_function->verification()->obligations.front();
  ASSERT_EQ(site.contract_scope, "call-site");
  ASSERT_TRUE(site.state == nve::ProofState::Proven);
  const nve::Obligation& clause =
      foo_function->verification()->obligations.front();
  ASSERT_EQ(site.contract_id, clause.contract_id);

  std::size_t call_site_markers = 0;
  for (const tir::Op& op : caller_function->operations()) {
    if (op.kind != tir::OpKind::VerifyObligation) continue;
    if (op.verification_scope != "call-site") continue;
    ++call_site_markers;
    ASSERT_EQ(op.verification_id, static_cast<int>(site.id));
    ASSERT_EQ(op.verification_contract, site.contract_id);
  }
  ASSERT_EQ(call_site_markers, 1u);
  const std::string printed = print_tir(*module);
  ASSERT_TRUE(printed.find("scope=call-site") != std::string::npos);
}

namespace {

struct VerifierProgram {
  DiagnosticEngine sema_diag;
  std::unique_ptr<Program> program;
  std::unordered_map<std::string, const FunctionDecl*> by_symbol;
  std::unordered_map<const FunctionDecl*, std::string> by_declaration;
};

bool prepare_verifier_program(VerifierProgram& out, const std::string& source) {
  out.program = parse_source(source, out.sema_diag);
  if (out.sema_diag.has_errors() || !out.program) return false;
  TypeChecker checker(out.sema_diag);
  if (!checker.check(*out.program)) return false;
  if (out.sema_diag.has_errors()) return false;
  for (const std::unique_ptr<FunctionDecl>& function : out.program->functions()) {
    if (!function) continue;
    const std::string symbol =
        function->has_link_symbol() ? function->link_symbol() : function->name();
    out.by_symbol[symbol] = function.get();
    out.by_declaration.emplace(function.get(), symbol);
  }
  return true;
}

}  // namespace

TEST(NveContractVerification, SummaryCacheReusedAndInvalidated) {
  VerifierProgram prepared;
  ASSERT_TRUE(prepare_verifier_program(
      prepared,
      "int function double_it(int x) {\n"
      "  return x * 2;\n"
      "}\n"
      "int function main() {\n"
      "  verify { assert double_it(2) == 4; assert double_it(2) == 4; }\n"
      "  return 0;\n"
      "}\n"));
  DiagnosticEngine diag;
  StaticVerifier verifier(diag, prepared.by_symbol, prepared.by_declaration);
  std::vector<Program*> programs{prepared.program.get()};
  verifier.run(programs);
  ASSERT_FALSE(diag.has_errors());
  // The same call twice in main computes one summary; later evaluations of
  // the same call (the verifier may re-evaluate a condition while refining
  // it) hit the cache.
  ASSERT_EQ(verifier.summaries_computed(), 1u);
  ASSERT_TRUE(verifier.summary_cache_hits() >= 1u);
  ASSERT_TRUE(verifier.summary_cache_misses() >= 1u);
  ASSERT_EQ(verifier.summary_invalidations(), 0u);

  // Explicit invalidation removes the cached summary and forces recomputation.
  verifier.invalidate_summary("double_it");
  ASSERT_EQ(verifier.summary_invalidations(), 1u);
  programs.assign({prepared.program.get()});
  verifier.run(programs);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(verifier.summaries_computed(), 2u);
}

TEST(NveContractVerification, SummaryCacheInvalidationCascadesToDependents) {
  VerifierProgram prepared;
  ASSERT_TRUE(prepare_verifier_program(
      prepared,
      "int function leaf(int x) {\n"
      "  return x * 2;\n"
      "}\n"
      "int function wrapper(int x) {\n"
      "  return leaf(x) + 1;\n"
      "}\n"
      "int function main() {\n"
      "  verify { assert wrapper(2) == 5; }\n"
      "  return 0;\n"
      "}\n"));
  DiagnosticEngine diag;
  StaticVerifier verifier(diag, prepared.by_symbol, prepared.by_declaration);
  std::vector<Program*> programs{prepared.program.get()};
  verifier.run(programs);
  ASSERT_FALSE(diag.has_errors());
  // wrapper calls leaf, then main calls wrapper: wrapper's summary depends on
  // leaf's definition, so the cache holds entries for both functions.
  const std::size_t first_computed = verifier.summaries_computed();
  ASSERT_TRUE(first_computed >= 2u);
  ASSERT_EQ(verifier.summary_invalidations(), 0u);

  // Invalidating the dependency must also remove the dependent summary.
  verifier.invalidate_summary("leaf");
  ASSERT_TRUE(verifier.summary_invalidations() >= 2u);

  programs.assign({prepared.program.get()});
  verifier.run(programs);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_TRUE(verifier.summaries_computed() >= first_computed + 2u);
}

// -------------------------------------------------------------- TIR integrity

TEST(NveTirIntegrity, ObligationMarkersAndTableSurviveLowering) {
  DiagnosticEngine diag;
  auto program = parse_source(
      wrap_main("  int x = 5;\n"
                "  verify { require x > 0; assert x == 5; }"),
      diag);
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*program));
  ASSERT_FALSE(diag.has_errors());

  TirBuilder builder(diag);
  auto module = builder.lower(*program);
  ASSERT_TRUE(module != nullptr);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_TRUE(verify_tir_module(*module, diag));
  ASSERT_FALSE(diag.has_errors());

  const tir::Function* main_function = nullptr;
  for (const auto& function : module->functions()) {
    if (function && function->name() == "main") main_function = function.get();
  }
  ASSERT_TRUE(main_function != nullptr);
  ASSERT_TRUE(main_function->verification() != nullptr);
  ASSERT_EQ(main_function->verification()->obligations.size(), 2u);

  std::size_t markers = 0;
  for (const tir::Op& op : main_function->operations()) {
    if (op.kind != tir::OpKind::VerifyObligation) continue;
    ++markers;
    ASSERT_TRUE(op.verification_kind == "require" ||
                op.verification_kind == "assert");
    ASSERT_TRUE(op.verification_state == "proven");
    ASSERT_FALSE(op.verification_source.empty());
  }
  ASSERT_EQ(markers, 2u);

  const std::string printed = print_tir(*module);
  ASSERT_TRUE(printed.find("tir.verify_obligation") != std::string::npos);
  ASSERT_TRUE(printed.find("// nve #1 require state=proven") !=
              std::string::npos);
  ASSERT_TRUE(printed.find("expr=\"x > 0\"") != std::string::npos);
}

TEST(NveTirIntegrity, ChangedTableRecordIsRejectedWithNRQ3053) {
  DiagnosticEngine diag;
  auto program =
      parse_source(wrap_main("  int x = 5;\n  verify { assert x == 5; }"), diag);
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
  nve::FunctionVerification altered = *main_function->verification();
  ASSERT_FALSE(altered.obligations.empty());
  altered.obligations[0].state = nve::ProofState::Unproven;
  main_function->set_verification(altered);

  DiagnosticEngine verify_diag;
  ASSERT_FALSE(verify_tir_module(*module, verify_diag));
  ASSERT_TRUE(find_diagnostic(verify_diag, "NRQ3053") != nullptr);
}

TEST(NveTirIntegrity, MissingMarkerIsRejectedWithNRQ3053) {
  DiagnosticEngine diag;
  auto program =
      parse_source(wrap_main("  int x = 5;\n  verify { assert x == 5; }"), diag);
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
  auto& operations = main_function->operations();
  bool removed = false;
  for (auto it = operations.begin(); it != operations.end(); ++it) {
    if (it->kind == tir::OpKind::VerifyObligation) {
      operations.erase(it);
      removed = true;
      break;
    }
  }
  ASSERT_TRUE(removed);

  DiagnosticEngine verify_diag;
  ASSERT_FALSE(verify_tir_module(*module, verify_diag));
  const Diagnostic* diagnostic = find_diagnostic(verify_diag, "NRQ3053");
  ASSERT_TRUE(diagnostic != nullptr);
  ASSERT_TRUE(diagnostic->message.find("no VerifyObligation marker") !=
              std::string::npos);
}

// --------------------------------------------------------- rejection engine

TEST(NveVerificationIR, RejectKindRoundTripsAndManifestsUseV4) {
  ASSERT_EQ(obligation_kind_name(ObligationKind::Reject), "reject");
  ObligationKind parsed = ObligationKind::Assert;
  ASSERT_TRUE(parse_obligation_kind("reject", parsed));
  ASSERT_TRUE(parsed == ObligationKind::Reject);
  ASSERT_FALSE(parse_obligation_kind("assume", parsed));

  FunctionVerification verification;
  verification.function_symbol = "main";
  verification.function_name = "main";
  Obligation obligation =
      make_obligation(1, ProofState::Proven, "x == 5");
  obligation.kind = ObligationKind::Reject;
  obligation.contract_scope = "function";
  verification.obligations.push_back(obligation);

  const std::string manifest = encode_manifest({verification});
  ASSERT_TRUE(manifest.rfind("NVE-MANIFEST-V5|", 0) == 0);
  ASSERT_TRUE(manifest.find("|main|main|1|reject|proven|") !=
              std::string::npos);
  std::vector<Obligation> decoded;
  ASSERT_TRUE(decode_manifest(manifest, decoded));
  ASSERT_EQ(decoded.size(), 1u);
  ASSERT_TRUE(decoded[0].kind == ObligationKind::Reject);

  // Changing the obligation kind text must invalidate the digest.
  std::string tampered = manifest;
  const std::size_t kind_position = tampered.find("|reject|");
  ASSERT_TRUE(kind_position != std::string::npos);
  tampered.replace(kind_position, std::string("|reject|").size(),
                   "|assert|");
  ASSERT_FALSE(decode_manifest(tampered, decoded));
}

TEST(NveRejection, ProvenFalseObligationRecordedWithoutRuntimeCode) {
  VerifiedProgram result;
  check_program(result, wrap_main(
                           "  int x = 5;\n"
                           "  verify { reject x == 6; }"));
  ASSERT_FALSE(result.diag.has_errors());
  ASSERT_TRUE(result.checked);
  ASSERT_EQ(result.program->verifications().size(), 1u);
  const FunctionVerification& verification =
      result.program->verifications().front();
  ASSERT_EQ(verification.obligations.size(), 1u);
  const Obligation& obligation = verification.obligations.front();
  ASSERT_TRUE(obligation.kind == ObligationKind::Reject);
  ASSERT_TRUE(obligation.state == ProofState::Proven);
  ASSERT_EQ(obligation.source_text, "x == 6");
  ASSERT_EQ(obligation.type_info, "bool");
  ASSERT_EQ(obligation.contract_scope, "function");
  ASSERT_TRUE(obligation.failure_category.empty());
  ASSERT_TRUE(obligation.reachable);
  ASSERT_TRUE(obligation.trust == TrustClassification::Verified);
  ASSERT_FALSE(obligation.rule.empty());
  ASSERT_TRUE(obligation.guidance.empty());
}

TEST(NveRejection, StandaloneRejectBlockRecordsEachForbidClause) {
  VerifiedProgram result;
  check_program(result, wrap_main(
                           "  int x = 5;\n"
                           "  reject { forbid x == 6; forbid x > 10; }"));
  ASSERT_FALSE(result.diag.has_errors());
  const FunctionVerification& verification =
      result.program->verifications().front();
  ASSERT_EQ(verification.obligations.size(), 2u);
  for (const Obligation& obligation : verification.obligations) {
    ASSERT_TRUE(obligation.kind == ObligationKind::Reject);
    ASSERT_TRUE(obligation.state == ProofState::Proven);
    ASSERT_EQ(obligation.contract_scope, "function");
    ASSERT_TRUE(obligation.failure_category.empty());
  }
  ASSERT_EQ(verification.obligations[0].id, 1u);
  ASSERT_EQ(verification.obligations[1].id, 2u);
  ASSERT_EQ(verification.obligations[0].source_text, "x == 6");
  ASSERT_EQ(verification.obligations[1].source_text, "x > 10");
}

TEST(NveRejection, ContradictedForbiddenStateReportsNRQ3051) {
  VerifiedProgram result;
  check_program(result, wrap_main(
                           "  int x = 5;\n"
                           "  verify { reject x == 5; }"));
  ASSERT_TRUE(result.diag.has_errors());
  ASSERT_TRUE(result.checked == false);
  const Diagnostic* diagnostic =
      find_diagnostic(result.diag, diag::kVerifyContradicted);
  ASSERT_TRUE(diagnostic != nullptr);
  ASSERT_TRUE(diagnostic_message_contains(
      result.diag, diag::kVerifyContradicted,
      "reject obligation 'x == 5' is contradicted"));
  ASSERT_TRUE(diagnostic_help_contains(result.diag, diag::kVerifyContradicted,
                                       "proof status: contradicted"));
  ASSERT_TRUE(diagnostic_help_contains(result.diag, diag::kVerifyContradicted,
                                       "failure category: forbidden_state"));
  ASSERT_TRUE(diagnostic_help_contains(result.diag, diag::kVerifyContradicted,
                                       "inferred: x = 5"));
  ASSERT_FALSE(diagnostic->suggestion.empty());
  ASSERT_FALSE(find_diagnostic(result.diag, diag::kVerifyUnproven) != nullptr);
  const Obligation& obligation =
      result.program->verifications().front().obligations.front();
  ASSERT_TRUE(obligation.kind == ObligationKind::Reject);
  ASSERT_TRUE(obligation.state == ProofState::Contradicted);
  ASSERT_EQ(obligation.failure_category, "forbidden_state");
  ASSERT_TRUE(obligation.trust == TrustClassification::Verified);
  ASSERT_TRUE(obligation.reachable);
  ASSERT_FALSE(obligation.explanation.empty());
  ASSERT_FALSE(obligation.guidance.empty());
}

TEST(NveRejection, TopLevelRejectIsNeverAssumed) {
  VerifiedProgram result;
  check_program(result,
                "int function f(int x) {\n"
                "  verify { reject x == 5; }\n"
                "  return 0;\n"
                "}\n" +
                    wrap_main("  return f(1);"));
  ASSERT_TRUE(result.diag.has_errors());
  const Diagnostic* diagnostic =
      find_diagnostic(result.diag, diag::kVerifyUnproven);
  ASSERT_TRUE(diagnostic != nullptr);
  ASSERT_TRUE(diagnostic_help_contains(result.diag, diag::kVerifyUnproven,
                                       "failure category: insufficient_information"));
  ASSERT_FALSE(find_diagnostic(result.diag, diag::kVerifyContradicted) !=
               nullptr);
  const FunctionVerification* verification =
      result.program->verification_for("f");
  ASSERT_TRUE(verification != nullptr);
  ASSERT_EQ(verification->obligations.size(), 1u);
  const Obligation& obligation = verification->obligations.front();
  ASSERT_TRUE(obligation.kind == ObligationKind::Reject);
  ASSERT_TRUE(obligation.state == ProofState::Unproven);
  ASSERT_EQ(obligation.failure_category, "insufficient_information");
  ASSERT_EQ(obligation.contract_scope, "function");
  ASSERT_TRUE(obligation.trust == TrustClassification::Verified);
  ASSERT_TRUE(obligation.explanation.find("cannot prove that the forbidden-") !=
              std::string::npos);
}

TEST(NveRejection, UnsupportedRejectFailsClosed) {
  VerifiedProgram result;
  check_program(result,
                "extern int function external(int x);\n" +
                    wrap_main("  verify { reject external(5) == 5; }"));
  ASSERT_TRUE(result.diag.has_errors());
  ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyUnsupported) !=
              nullptr);
  ASSERT_FALSE(find_diagnostic(result.diag, diag::kVerifyUnproven) != nullptr);
  ASSERT_TRUE(diagnostic_help_contains(result.diag, diag::kVerifyUnsupported,
                                       "proof status: unsupported"));
  ASSERT_TRUE(diagnostic_help_contains(result.diag, diag::kVerifyUnsupported,
                                       "failure category: unverified_call"));
  const Obligation& obligation =
      result.program->verifications().front().obligations.front();
  ASSERT_TRUE(obligation.kind == ObligationKind::Reject);
  ASSERT_TRUE(obligation.state == ProofState::Unsupported);
  ASSERT_EQ(obligation.failure_category, "unverified_call");
  ASSERT_TRUE(obligation.explanation.find(
                  "cannot analyze the forbidden-state predicate") !=
              std::string::npos);
}

TEST(NveRejection, BranchEarlyReturnAndUnreachablePaths) {
  {
    VerifiedProgram result;
    check_program(result,
                  "int function f(int x) {\n"
                  "  if (x > 0) { verify { reject x <= 0; } }\n"
                  "  if (x < 0) { return 0; }\n"
                  "  verify { reject x < 0; }\n"
                  "  return 0;\n"
                  "}\n" +
                      wrap_main("  return f(1);"));
    ASSERT_FALSE(result.diag.has_errors());
    const FunctionVerification* verification =
        result.program->verification_for("f");
    ASSERT_TRUE(verification != nullptr);
    ASSERT_EQ(verification->obligations.size(), 2u);
    for (const Obligation& obligation : verification->obligations) {
      ASSERT_TRUE(obligation.kind == ObligationKind::Reject);
      ASSERT_TRUE(obligation.state == ProofState::Proven);
      ASSERT_TRUE(obligation.reachable);
    }
  }
  {
    VerifiedProgram result;
    check_program(result, wrap_main(
                             "  int x = 5;\n"
                             "  if (x > 0) { verify { reject x > 0; } }"));
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyContradicted) !=
                nullptr);
  }
  {
    VerifiedProgram result;
    check_program(result, wrap_main(
                             "  int x = 5;\n"
                             "  if (x < 0) { verify { reject x > 100; } }"));
    ASSERT_FALSE(result.diag.has_errors());
    const Obligation& obligation =
        result.program->verifications().front().obligations.front();
    ASSERT_TRUE(obligation.kind == ObligationKind::Reject);
    ASSERT_TRUE(obligation.state == ProofState::Proven);
    ASSERT_FALSE(obligation.reachable);
    ASSERT_EQ(obligation.rule, "unreachable_path");
  }
}

TEST(NveRejection, MutationInvalidatesEarlierRejectProof) {
  {
    VerifiedProgram result;
    check_program(result, wrap_main(
                             "  var int x = 0;\n"
                             "  x = 5;\n"
                             "  verify { reject x == 5; }"));
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyContradicted) !=
                nullptr);
  }
  {
    VerifiedProgram result;
    check_program(result, wrap_main(
                             "  var int x = 5;\n"
                             "  verify { reject x == 6; }\n"
                             "  x = 6;\n"
                             "  verify { reject x == 6; }"));
    ASSERT_TRUE(result.diag.has_errors());
    const FunctionVerification& verification =
        result.program->verifications().front();
    ASSERT_EQ(verification.obligations.size(), 2u);
    ASSERT_TRUE(verification.obligations[0].state == ProofState::Proven);
    ASSERT_TRUE(verification.obligations[1].state == ProofState::Contradicted);
    ASSERT_EQ(verification.obligations[1].failure_category, "forbidden_state");
  }
}

TEST(NveRejection, LoopWithoutInvariantStaysUnproven) {
  VerifiedProgram result;
  check_program(result, wrap_main(
                           "  var i = 0;\n"
                           "  while (i < 10) {\n"
                           "    verify { reject i >= 0; }\n"
                           "    i = i + 1;\n"
                           "  }"));
  ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyUnproven) != nullptr);
  ASSERT_FALSE(find_diagnostic(result.diag, diag::kVerifyContradicted) !=
               nullptr);
}

TEST(NveRejection, ContractsInteractWithoutBypassingRejection) {
  {
    VerifiedProgram result;
    check_program(result,
                  "int function positive(int x) {\n"
                  "  verify { require x > 0; reject x <= 0; }\n"
                  "  return x;\n"
                  "}\n" +
                      wrap_main("  return positive(1);"));
    ASSERT_FALSE(result.diag.has_errors());
    const FunctionVerification* verification =
        result.program->verification_for("positive");
    ASSERT_TRUE(verification != nullptr);
    ASSERT_EQ(verification->obligations.size(), 2u);
    const Obligation& precondition = verification->obligations[0];
    const Obligation& rejection = verification->obligations[1];
    ASSERT_TRUE(precondition.kind == ObligationKind::Require);
    ASSERT_TRUE(rejection.kind == ObligationKind::Reject);
    ASSERT_TRUE(rejection.state == ProofState::Proven);
    // The reject proof depends on the assumed entry precondition, so it is
    // reported with assumed trust rather than as an unconditional proof.
    ASSERT_TRUE(rejection.trust == TrustClassification::Assumed);
    bool depends = false;
    for (std::uint64_t id : rejection.dependencies)
      if (id == precondition.id) depends = true;
    ASSERT_TRUE(depends);
  }
  {
    VerifiedProgram result;
    check_program(result,
                  "int function positive(int x) {\n"
                  "  verify { require x > 0; reject x > 0; }\n"
                  "  return 0;\n"
                  "}\n" +
                      wrap_main("  return positive(1);"));
    ASSERT_TRUE(result.diag.has_errors());
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kVerifyContradicted) !=
                nullptr);
    ASSERT_TRUE(diagnostic_help_contains(result.diag, diag::kVerifyContradicted,
                                         "failure category: forbidden_state"));
    const FunctionVerification* verification =
        result.program->verification_for("positive");
    ASSERT_TRUE(verification != nullptr);
    ASSERT_EQ(verification->obligations.size(), 2u);
    const Obligation& rejection = verification->obligations[1];
    ASSERT_TRUE(rejection.kind == ObligationKind::Reject);
    ASSERT_TRUE(rejection.state == ProofState::Contradicted);
    ASSERT_EQ(rejection.failure_category, "forbidden_state");
  }
}

TEST(NveRejection, SummaryProofIncludesRejectClauses) {
  VerifiedProgram result;
  check_program(result,
                "int function safe_guard(int x) {\n"
                "  if (x < 0) { return 0; }\n"
                "  verify { reject x < 0; }\n"
                "  return x + 1;\n"
                "}\n" +
                    wrap_main("  verify { assert safe_guard(5) == 6; }"));
  ASSERT_FALSE(result.diag.has_errors());
  const FunctionVerification* verification =
      result.program->verification_for("safe_guard");
  ASSERT_TRUE(verification != nullptr);
  bool found_reject = false;
  for (const Obligation& obligation : verification->obligations) {
    if (obligation.kind == ObligationKind::Reject) {
      found_reject = true;
      ASSERT_TRUE(obligation.state == ProofState::Proven);
    }
  }
  ASSERT_TRUE(found_reject);
}

TEST(NveRejection, UnsupportedAndConditionalFormsUseNRQ2022) {
  struct Case {
    std::string snippet;
    std::string needle;
  };
  const std::vector<Case> cases = {
      {"verify { reject runtime { forbid x == 5; } }", "reject runtime"},
      {"verify { reject hybrid { forbid x == 5; } }", "reject hybrid"},
      {"verify { reject x == 5 if x > 0; }", "conditional rejection"},
      {"verify { forbid x == 5; }", "forbid"},
      {"reject { forbid x == 5 when x > 0; }", "conditional rejection"},
      {"reject x += 1 if x == uint.MAX;", "conditional or operation-form"},
  };
  for (const Case& entry : cases) {
    VerifiedProgram result;
    result.program = parse_source(
        wrap_main("  int x = 5;\n  " + entry.snippet), result.diag);
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kUnsupportedVerifyMode) !=
                nullptr);
    ASSERT_TRUE(diagnostic_message_contains(
        result.diag, diag::kUnsupportedVerifyMode, entry.needle));
    ASSERT_FALSE(find_diagnostic(result.diag, diag::kUnexpectedToken) != nullptr);
    ASSERT_FALSE(find_diagnostic(result.diag, diag::kExpectedToken) != nullptr);
  }
}

TEST(NveRejection, MalformedRejectSyntaxUsesNRQ2021) {
  struct Case {
    std::string snippet;
    std::string needle;
  };
  const std::vector<Case> cases = {
      {"verify { reject ; }", "after 'reject'"},
      {"reject { }", "at least one 'forbid'"},
      {"reject { assert x == 5; }", "may contain only 'forbid"},
      {"reject { forbid ; }", "after 'forbid'"},
      {"reject { forbid x == 5 }", "expected ';'"},
  };
  for (const Case& entry : cases) {
    VerifiedProgram result;
    result.program = parse_source(
        wrap_main("  int x = 5;\n  " + entry.snippet), result.diag);
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kInvalidVerifySyntax) !=
                nullptr);
    ASSERT_TRUE(diagnostic_message_contains(result.diag,
                                            diag::kInvalidVerifySyntax,
                                            entry.needle));
  }
}

TEST(NveRejection, TypeAndContextChecksApplyToReject) {
  {
    VerifiedProgram result;
    check_program(result, wrap_main(
                             "  int n = 5;\n"
                             "  verify { reject n; }"));
    ASSERT_TRUE(diagnostic_message_contains(result.diag,
                                            diag::kInvalidVerifyContext,
                                            "'reject' condition must be 'bool'"));
  }
  {
    VerifiedProgram result;
    check_program(result, wrap_main(
                             "  int x = 5;\n"
                             "  verify { reject old(x) == 5; }"));
    ASSERT_TRUE(diagnostic_message_contains(
        result.diag, diag::kInvalidVerifyContext,
        "'old(...)' is only valid in an 'ensure' postcondition"));
  }
  {
    VerifiedProgram result;
    check_program(result,
                  "int function f() {\n"
                  "  verify { reject result == 0; }\n"
                  "  return 1;\n"
                  "}\n" +
                      wrap_main("  return f();"));
    ASSERT_TRUE(diagnostic_message_contains(
        result.diag, diag::kInvalidVerifyContext,
        "'result' is only valid in an 'ensure' postcondition"));
  }
}

TEST(NveRejection, AsyncAndComptimeRejectAreRejected) {
  {
    VerifiedProgram result;
    result.program = parse_source(
        "async int function f() {\n"
        "  verify { reject 1 == 2; }\n"
        "  return 0;\n"
        "}\n" +
            wrap_main("  return 0;"),
        result.diag);
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kInvalidVerifyContext) !=
                nullptr);
    ASSERT_TRUE(diagnostic_message_contains(
        result.diag, diag::kInvalidVerifyContext, "async"));
    ASSERT_FALSE(find_diagnostic(result.diag, diag::kAsyncUnsupported) !=
                 nullptr);
  }
  {
    VerifiedProgram result;
    result.program = parse_source(
        "async int function f() {\n"
        "  reject { forbid 1 == 2; }\n"
        "  return 0;\n"
        "}\n" +
            wrap_main("  return 0;"),
        result.diag);
    ASSERT_TRUE(find_diagnostic(result.diag, diag::kInvalidVerifyContext) !=
                nullptr);
    ASSERT_TRUE(diagnostic_message_contains(
        result.diag, diag::kInvalidVerifyContext, "async"));
  }
  {
    VerifiedProgram result;
    check_program(result,
                  "comptime int function f(int n) {\n"
                  "  verify { reject n == 0; }\n"
                  "  return n;\n"
                  "}\n" +
                      wrap_main("  return f(1);"));
    ASSERT_TRUE(diagnostic_message_contains(result.diag,
                                            diag::kInvalidVerifyContext,
                                            "compile-time function"));
  }
  {
    VerifiedProgram result;
    check_program(result,
                  "comptime int function f(int n) {\n"
                  "  reject { forbid n == 0; }\n"
                  "  return n;\n"
                  "}\n" +
                      wrap_main("  return f(1);"));
    ASSERT_TRUE(diagnostic_message_contains(result.diag,
                                            diag::kInvalidVerifyContext,
                                            "'reject' is not supported in a "
                                            "compile-time function"));
  }
}

TEST(NveRejection, TirMarkersManifestAndTamperingForReject) {
  DiagnosticEngine diag;
  auto program = parse_source(
      wrap_main("  int x = 5;\n  verify { reject x == 6; }"), diag);
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*program));
  ASSERT_FALSE(diag.has_errors());

  const std::string manifest = encode_manifest(program->verifications());
  ASSERT_TRUE(manifest.rfind("NVE-MANIFEST-V5|", 0) == 0);
  ASSERT_TRUE(manifest.find("|main|main|1|reject|proven|") !=
              std::string::npos);

  TirBuilder builder(diag);
  auto module = builder.lower(*program);
  ASSERT_TRUE(module != nullptr);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_TRUE(verify_tir_module(*module, diag));
  ASSERT_FALSE(diag.has_errors());

  tir::Function* main_function = nullptr;
  for (auto& function : module->functions()) {
    if (function && function->name() == "main") main_function = function.get();
  }
  ASSERT_TRUE(main_function != nullptr);
  ASSERT_TRUE(main_function->verification() != nullptr);
  ASSERT_EQ(main_function->verification()->obligations.size(), 1u);
  ASSERT_TRUE(main_function->verification()->obligations.front().kind ==
              nve::ObligationKind::Reject);
  std::size_t markers = 0;
  for (const tir::Op& op : main_function->operations()) {
    if (op.kind != tir::OpKind::VerifyObligation) continue;
    ++markers;
    ASSERT_EQ(op.verification_kind, "reject");
    ASSERT_EQ(op.verification_state, "proven");
    ASSERT_EQ(op.verification_source, "x == 6");
    ASSERT_EQ(op.verification_scope, "function");
  }
  ASSERT_EQ(markers, 1u);
  const std::string printed = print_tir(*module);
  ASSERT_TRUE(printed.find("// nve #1 reject state=proven") !=
              std::string::npos);

  nve::FunctionVerification altered = *main_function->verification();
  ASSERT_FALSE(altered.obligations.empty());
  altered.obligations[0].kind = nve::ObligationKind::Assert;
  main_function->set_verification(altered);
  DiagnosticEngine verify_diag;
  ASSERT_FALSE(verify_tir_module(*module, verify_diag));
  ASSERT_TRUE(find_diagnostic(verify_diag, "NRQ3053") != nullptr);
}
