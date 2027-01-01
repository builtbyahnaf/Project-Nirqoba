// NVE Phase 9 (1.212-beta) proof system unit and adversarial tests:
// ProofCrypto, ProofIR, ProofChecker (positive rules + negative/adversarial),
// ProofSerializer, ProofCache/DependencyGraph, and ProofGenerator/AI boundary.

#include "test_harness.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "nirqoba/NVE/ProofCache.h"
#include "nirqoba/NVE/ProofChecker.h"
#include "nirqoba/NVE/ProofCrypto.h"
#include "nirqoba/NVE/ProofGenerator.h"
#include "nirqoba/NVE/ProofIR.h"
#include "nirqoba/NVE/ProofSerializer.h"
#include "nirqoba/NVE/VerificationIR.h"

using namespace nirq::nve::proof;

namespace {

ProofObligation make_obligation(const std::string& id, const Proposition& prop) {
  ProofObligation ob;
  ob.obligation_id = id;
  ob.proposition = prop;
  ob.source_file = "proof_unit.nrqba";
  ob.source_line = 10;
  ob.source_column = 5;
  ob.origin_kind = "manual";
  ob.spec_sha256 = prop.sha256();
  return ob;
}

ProofCertificate make_cert(const std::string& obligation_id,
                           std::vector<ProofStep> steps,
                           std::uint64_t conclusion_step_id) {
  ProofCertificate cert;
  cert.format_version = "NVE-PROOF-V1";
  cert.obligation_id = obligation_id;
  cert.generator_kind = "unit-test";
  cert.steps = std::move(steps);
  cert.conclusion_step_id = conclusion_step_id;
  return cert;
}

ProofStep make_step(std::uint64_t id,
                    ProofRule rule,
                    Proposition conclusion,
                    std::vector<std::uint64_t> premises = {},
                    std::string label = {},
                    std::uint64_t discharged_step_id = 0,
                    std::string ref_prop_sha256 = {}) {
  ProofStep s;
  s.step_id = id;
  s.rule = rule;
  s.conclusion = std::move(conclusion);
  s.premises = std::move(premises);
  s.discharged_step_id = discharged_step_id;
  s.label = std::move(label);
  s.ref_prop_sha256 = std::move(ref_prop_sha256);
  return s;
}

Proposition make_deep_not(std::size_t depth) {
  Proposition p = Proposition::make_bool(true);
  for (std::size_t i = 1; i < depth; ++i) {
    p = Proposition::make_not(std::move(p));
  }
  return p;
}

} // namespace

// ============================================================================
// 1. ProofCrypto — SHA-256 Known-Answer Vectors & Constant-Time Equality
// ============================================================================

TEST(NveProofCrypto, Sha256EmptyString) {
  ASSERT_EQ(
      sha256_hex(""),
      std::string(
          "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
}

TEST(NveProofCrypto, Sha256Abc) {
  ASSERT_EQ(
      sha256_hex("abc"),
      std::string(
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
}

TEST(NveProofCrypto, ConstantTimeEqual) {
  ASSERT_TRUE(constant_time_equal("", ""));
  ASSERT_TRUE(constant_time_equal("abcdef0123", "abcdef0123"));
  ASSERT_TRUE(!constant_time_equal("abcdef0123", "abcdef0124"));
  ASSERT_TRUE(!constant_time_equal("short", "longer"));
  ASSERT_TRUE(!constant_time_equal("longer", "short"));
}

// ============================================================================
// 2. ProofIR — Statuses, Exit Codes, Propositions, Depth Cap
// ============================================================================

TEST(NveProofIR, StatusNamesRoundTripAndExitCodes) {
  const ProofStatus all_statuses[] = {
      ProofStatus::Proven,
      ProofStatus::Disproven,
      ProofStatus::Unproven,
      ProofStatus::Unsupported,
      ProofStatus::InvalidCertificate,
      ProofStatus::ResourceLimit,
  };
  const int expected_codes[] = {0, 2, 3, 4, 5, 6};

  for (std::size_t i = 0; i < 6; ++i) {
    ProofStatus parsed = ProofStatus::Unproven;
    std::string_view name = proof_status_name(all_statuses[i]);
    ASSERT_TRUE(!name.empty());
    ASSERT_TRUE(parse_proof_status(name, parsed));
    ASSERT_TRUE(parsed == all_statuses[i]);
    ASSERT_EQ(proof_status_exit_code(all_statuses[i]), expected_codes[i]);
  }

  ProofStatus bogus = ProofStatus::Proven;
  ASSERT_TRUE(!parse_proof_status("NotARealStatus", bogus));
}

TEST(NveProofIR, PropAndRuleNamesRoundTrip) {
  const PropKind kinds[] = {
      PropKind::BoolConst, PropKind::IntConst, PropKind::Var,
      PropKind::Not,       PropKind::And,      PropKind::Or,
      PropKind::Implies,   PropKind::Iff,      PropKind::Eq,
      PropKind::Ne,        PropKind::Lt,       PropKind::Le,
      PropKind::Gt,        PropKind::Ge,       PropKind::InRange,
      PropKind::ForAll,    PropKind::Exists,
  };
  for (PropKind k : kinds) {
    PropKind parsed = PropKind::BoolConst;
    ASSERT_TRUE(parse_prop_kind(prop_kind_name(k), parsed));
    ASSERT_TRUE(parsed == k);
  }

  const ProofRule rules[] = {
      ProofRule::Assumption,      ProofRule::Axiom,
      ProofRule::TrueIntro,       ProofRule::Refl,
      ProofRule::AndIntro,        ProofRule::AndElimLeft,
      ProofRule::AndElimRight,    ProofRule::OrIntroLeft,
      ProofRule::OrIntroRight,    ProofRule::ImpliesElim,
      ProofRule::ImpliesIntro,    ProofRule::OrElim,
      ProofRule::NotIntro,        ProofRule::NotElim,
      ProofRule::DoubleNegElim,   ProofRule::ExFalso,
      ProofRule::IntCompareEval,
      ProofRule::IntervalEntails, ProofRule::IntervalCompare,
      ProofRule::DependencyRef,
  };
  for (ProofRule r : rules) {
    ProofRule parsed = ProofRule::Assumption;
    ASSERT_TRUE(parse_proof_rule(proof_rule_name(r), parsed));
    ASSERT_TRUE(parsed == r);
  }
}

TEST(NveProofIR, PropositionFactoriesEqualityCanonicalAndSha256) {
  Proposition a1 = Proposition::make_binary(
      PropKind::And,
      Proposition::make_in_range("x", 0, 10),
      Proposition::make_binary(PropKind::Lt, Proposition::make_var("x"),
                               Proposition::make_int(42)));
  Proposition a2 = Proposition::make_binary(
      PropKind::And,
      Proposition::make_in_range("x", 0, 10),
      Proposition::make_binary(PropKind::Lt, Proposition::make_var("x"),
                               Proposition::make_int(42)));
  Proposition b = Proposition::make_binary(
      PropKind::And,
      Proposition::make_in_range("x", 0, 11),
      Proposition::make_binary(PropKind::Lt, Proposition::make_var("x"),
                               Proposition::make_int(42)));

  ASSERT_TRUE(a1.equals(a2));
  ASSERT_TRUE(!a1.equals(b));
  ASSERT_EQ(a1.canonical_string(), a2.canonical_string());
  ASSERT_TRUE(a1.canonical_string() != b.canonical_string());
  ASSERT_EQ(a1.sha256(), a2.sha256());
  ASSERT_EQ(a1.sha256().size(), static_cast<std::size_t>(64));
  ASSERT_TRUE(a1.sha256() != b.sha256());
}

TEST(NveProofIR, DeeplyNestedPropositionDepthCapped) {
  // Build an iterative chain deeper than kHardMaxDepth without recursion.
  Proposition p = Proposition::make_bool(true);
  for (std::size_t i = 0; i < Proposition::kHardMaxDepth + 50; ++i) {
    Proposition next;
    next.kind = PropKind::Not;
    next.children.push_back(std::move(p));
    p = std::move(next);
  }
  const std::size_t d = p.depth();
  ASSERT_TRUE(d <= Proposition::kHardMaxDepth + 1);
  ASSERT_TRUE(d >= Proposition::kHardMaxDepth);
}

// ============================================================================
// 3. ProofChecker — Positive Rules & TrustReport
// ============================================================================

TEST(NveProofChecker, TrueIntroAndRefl) {
  ProofChecker checker;

  // TrueIntro
  {
    Proposition prop = Proposition::make_bool(true);
    ProofObligation ob = make_obligation("obl-true", prop);
    ProofCertificate cert =
        make_cert(ob.obligation_id, {make_step(1, ProofRule::TrueIntro, prop)}, 1);
    TrustReport r = checker.verify(ob, cert);
    ASSERT_TRUE(r.status == ProofStatus::Proven);
    ASSERT_TRUE(!r.generator_trusted);
    ASSERT_TRUE(!r.tcb_components.empty());
    ASSERT_TRUE(!r.spec_validity_note.empty());
  }

  // Refl
  {
    Proposition prop = Proposition::make_binary(
        PropKind::Eq, Proposition::make_var("x"), Proposition::make_var("x"));
    ProofObligation ob = make_obligation("obl-refl", prop);
    ProofCertificate cert =
        make_cert(ob.obligation_id, {make_step(1, ProofRule::Refl, prop)}, 1);
    TrustReport r = checker.verify(ob, cert);
    ASSERT_TRUE(r.status == ProofStatus::Proven);
    ASSERT_TRUE(!r.generator_trusted);
  }
}

TEST(NveProofChecker, AndIntroAndElims) {
  ProofChecker checker;
  Proposition t = Proposition::make_bool(true);
  Proposition eq = Proposition::make_binary(
      PropKind::Eq, Proposition::make_var("n"), Proposition::make_var("n"));
  Proposition conj = Proposition::make_binary(PropKind::And, t, eq);

  // AndIntro -> AndElimRight -> AndElimLeft -> AndIntro
  ProofObligation ob = make_obligation("obl-and", conj);
  std::vector<ProofStep> steps = {
      make_step(1, ProofRule::TrueIntro, t),
      make_step(2, ProofRule::Refl, eq),
      make_step(3, ProofRule::AndIntro, conj, {1, 2}),
      make_step(4, ProofRule::AndElimLeft, t, {3}),
      make_step(5, ProofRule::AndElimRight, eq, {3}),
      make_step(6, ProofRule::AndIntro, conj, {4, 5}),
  };
  ProofCertificate cert = make_cert(ob.obligation_id, std::move(steps), 6);
  TrustReport r = checker.verify(ob, cert);
  ASSERT_TRUE(r.status == ProofStatus::Proven);
}

TEST(NveProofChecker, OrIntros) {
  ProofChecker checker;
  Proposition t = Proposition::make_bool(true);
  Proposition p = Proposition::make_var("P");
  Proposition or_left = Proposition::make_binary(PropKind::Or, t, p);
  Proposition or_right = Proposition::make_binary(PropKind::Or, p, t);

  {
    ProofObligation ob = make_obligation("obl-or-l", or_left);
    ProofCertificate cert = make_cert(
        ob.obligation_id,
        {make_step(1, ProofRule::TrueIntro, t),
         make_step(2, ProofRule::OrIntroLeft, or_left, {1})},
        2);
    ASSERT_TRUE(checker.verify(ob, cert).status == ProofStatus::Proven);
  }
  {
    ProofObligation ob = make_obligation("obl-or-r", or_right);
    ProofCertificate cert = make_cert(
        ob.obligation_id,
        {make_step(1, ProofRule::TrueIntro, t),
         make_step(2, ProofRule::OrIntroRight, or_right, {1})},
        2);
    ASSERT_TRUE(checker.verify(ob, cert).status == ProofStatus::Proven);
  }
}

TEST(NveProofChecker, ImpliesIntroAndElim) {
  ProofChecker checker;
  Proposition p = Proposition::make_var("P");
  Proposition q = Proposition::make_var("Q");
  Proposition p_imp_p = Proposition::make_binary(PropKind::Implies, p, p);

  // ImpliesIntro: assume P (step 1), discharge 1 to get P -> P (step 2).
  {
    ProofObligation ob = make_obligation("obl-imp-intro", p_imp_p);
    ProofCertificate cert = make_cert(
        ob.obligation_id,
        {make_step(1, ProofRule::Assumption, p, {}, "hyp_p"),
         make_step(2, ProofRule::ImpliesIntro, p_imp_p, {1}, "", 1)},
        2);
    cert.declared_assumptions = {"hyp_p"};
    TrustReport r = checker.verify(ob, cert);
    ASSERT_TRUE(r.status == ProofStatus::Proven);
  }

  // ImpliesElim (modus ponens): assume P, assume P -> Q, derive Q.
  {
    Proposition p_imp_q = Proposition::make_binary(PropKind::Implies, p, q);
    ProofObligation ob = make_obligation("obl-mp", q);
    ProofCertificate cert = make_cert(
        ob.obligation_id,
        {make_step(1, ProofRule::Assumption, p, {}, "hyp_p"),
         make_step(2, ProofRule::Assumption, p_imp_q, {}, "hyp_pq"),
         make_step(3, ProofRule::ImpliesElim, q, {1, 2})},
        3);
    cert.declared_assumptions = {"hyp_p", "hyp_pq"};
    TrustReport r = checker.verify(ob, cert);
    ASSERT_TRUE(r.status == ProofStatus::Proven);
    ASSERT_EQ(r.trusted_assumptions.size(), static_cast<std::size_t>(2));
  }
}

TEST(NveProofChecker, DoubleNegElimAndExFalso) {
  ProofChecker checker;
  Proposition a = Proposition::make_var("A");
  Proposition not_not_a = Proposition::make_not(Proposition::make_not(a));

  // DoubleNegElim
  {
    ProofObligation ob = make_obligation("obl-dne", a);
    ProofCertificate cert = make_cert(
        ob.obligation_id,
        {make_step(1, ProofRule::Assumption, not_not_a, {}, "nn_a"),
         make_step(2, ProofRule::DoubleNegElim, a, {1})},
        2);
    cert.declared_assumptions = {"nn_a"};
    ASSERT_TRUE(checker.verify(ob, cert).status == ProofStatus::Proven);
  }

  // ExFalso
  {
    Proposition f = Proposition::make_bool(false);
    ProofObligation ob = make_obligation("obl-efq", a);
    ProofCertificate cert = make_cert(
        ob.obligation_id,
        {make_step(1, ProofRule::Assumption, f, {}, "false_hyp"),
         make_step(2, ProofRule::ExFalso, a, {1})},
        2);
    cert.declared_assumptions = {"false_hyp"};
    ASSERT_TRUE(checker.verify(ob, cert).status == ProofStatus::Proven);
  }
}

TEST(NveProofChecker, IntCompareEvalAndBoundaries) {
  ProofChecker checker;
  const std::int64_t imin = std::numeric_limits<std::int64_t>::min();
  const std::int64_t imax = std::numeric_limits<std::int64_t>::max();

  Proposition prop = Proposition::make_binary(
      PropKind::Lt, Proposition::make_int(imin), Proposition::make_int(imax));
  ProofObligation ob = make_obligation("obl-int-boundary", prop);
  ProofCertificate cert = make_cert(
      ob.obligation_id, {make_step(1, ProofRule::IntCompareEval, prop)}, 1);
  ASSERT_TRUE(checker.verify(ob, cert).status == ProofStatus::Proven);

  Proposition eq_prop = Proposition::make_binary(
      PropKind::Eq, Proposition::make_int(7), Proposition::make_int(7));
  ProofObligation ob_eq = make_obligation("obl-int-eq", eq_prop);
  ProofCertificate cert_eq = make_cert(
      ob_eq.obligation_id, {make_step(1, ProofRule::IntCompareEval, eq_prop)}, 1);
  ASSERT_TRUE(checker.verify(ob_eq, cert_eq).status == ProofStatus::Proven);
}

TEST(NveProofChecker, IntervalEntails) {
  ProofChecker checker;
  Proposition tight = Proposition::make_in_range("i", 2, 8);
  Proposition wide = Proposition::make_in_range("i", 0, 10);

  ProofObligation ob = make_obligation("obl-ientails", wide);
  ProofCertificate cert = make_cert(
      ob.obligation_id,
      {make_step(1, ProofRule::Assumption, tight, {}, "range_i"),
       make_step(2, ProofRule::IntervalEntails, wide, {1})},
      2);
  cert.declared_assumptions = {"range_i"};
  ASSERT_TRUE(checker.verify(ob, cert).status == ProofStatus::Proven);
}

TEST(NveProofChecker, IntervalCompareBothOrderings) {
  ProofChecker checker;
  Proposition range = Proposition::make_in_range("x", 5, 10);

  // (Var, IntConst): x >= 5
  {
    Proposition cmp = Proposition::make_binary(
        PropKind::Ge, Proposition::make_var("x"), Proposition::make_int(5));
    ProofObligation ob = make_obligation("obl-icmp-vi", cmp);
    ProofCertificate cert = make_cert(
        ob.obligation_id,
        {make_step(1, ProofRule::Assumption, range, {}, "range_x"),
         make_step(2, ProofRule::IntervalCompare, cmp, {1})},
        2);
    cert.declared_assumptions = {"range_x"};
    ASSERT_TRUE(checker.verify(ob, cert).status == ProofStatus::Proven);
  }

  // (IntConst, Var): 11 > x
  {
    Proposition cmp = Proposition::make_binary(
        PropKind::Gt, Proposition::make_int(11), Proposition::make_var("x"));
    ProofObligation ob = make_obligation("obl-icmp-iv", cmp);
    ProofCertificate cert = make_cert(
        ob.obligation_id,
        {make_step(1, ProofRule::Assumption, range, {}, "range_x"),
         make_step(2, ProofRule::IntervalCompare, cmp, {1})},
        2);
    cert.declared_assumptions = {"range_x"};
    ASSERT_TRUE(checker.verify(ob, cert).status == ProofStatus::Proven);
  }
}

TEST(NveProofChecker, DependencyRefValidHashMatch) {
  ProofChecker checker;
  Proposition lemma_prop = Proposition::make_bool(true);
  const std::string lemma_hash = lemma_prop.sha256();

  CheckerContext ctx;
  VerifiedDependency dep;
  dep.obligation_id = "lemma-1";
  dep.prop_sha256 = lemma_hash;
  dep.status = ProofStatus::Proven;
  ctx.dependencies.emplace(dep.obligation_id, dep);

  ProofObligation ob = make_obligation("obl-dep-ok", lemma_prop);
  ProofCertificate cert = make_cert(
      ob.obligation_id,
      {make_step(1, ProofRule::DependencyRef, lemma_prop, {}, "lemma-1", 0,
                 lemma_hash)},
      1);
  cert.dependencies = {"lemma-1"};

  TrustReport r = checker.verify(ob, cert, ctx);
  ASSERT_TRUE(r.status == ProofStatus::Proven);
  ASSERT_EQ(r.dependencies_used.size(), static_cast<std::size_t>(1));
  ASSERT_EQ(r.dependencies_used[0], std::string("lemma-1"));
}

TEST(NveProofChecker, AssumptionsAndAxiomsTrustReport) {
  ProofChecker checker;
  Proposition p = Proposition::make_var("P");
  Proposition q = Proposition::make_var("Q");
  Proposition pq = Proposition::make_binary(PropKind::And, p, q);

  ProofObligation ob = make_obligation("obl-trust", pq);
  ProofCertificate cert = make_cert(
      ob.obligation_id,
      {make_step(1, ProofRule::Assumption, p, {}, "assump_p"),
       make_step(2, ProofRule::Axiom, q, {}, "axiom_q"),
       make_step(3, ProofRule::AndIntro, pq, {1, 2})},
      3);
  cert.declared_assumptions = {"assump_p"};
  cert.declared_axioms = {"axiom_q"};
  cert.generator_kind = "trusted"; // Checker must STILL treat as untrusted.

  TrustReport r = checker.verify(ob, cert);
  ASSERT_TRUE(r.status == ProofStatus::Proven);
  ASSERT_TRUE(!r.generator_trusted);
  ASSERT_EQ(r.trusted_assumptions.size(), static_cast<std::size_t>(1));
  ASSERT_EQ(r.trusted_assumptions[0], std::string("assump_p"));
  ASSERT_EQ(r.trusted_axioms.size(), static_cast<std::size_t>(1));
  ASSERT_EQ(r.trusted_axioms[0], std::string("axiom_q"));
  ASSERT_TRUE(!r.tcb_components.empty());
  ASSERT_TRUE(!r.spec_validity_note.empty());
}

TEST(NveProofChecker, TrustReportFormattingTextAndJson) {
  ProofChecker checker;
  Proposition t = Proposition::make_bool(true);
  ProofObligation ob = make_obligation("obl-fmt", t);
  ProofCertificate cert =
      make_cert(ob.obligation_id, {make_step(1, ProofRule::TrueIntro, t)}, 1);
  TrustReport r = checker.verify(ob, cert);
  const std::string text = r.format_text();
  const std::string json = r.format_json();
  ASSERT_TRUE(text.find("obl-fmt") != std::string::npos);
  ASSERT_TRUE(json.find("\"obl-fmt\"") != std::string::npos);
  ASSERT_TRUE(json.find("\"generator_trusted\"") != std::string::npos);
}

// ============================================================================
// 4. ProofChecker — Negative & Adversarial Cases
// ============================================================================

TEST(NveProofChecker, FalseIntCompareEvalDisproven) {
  ProofChecker checker;
  Proposition prop = Proposition::make_binary(
      PropKind::Lt, Proposition::make_int(10), Proposition::make_int(3));
  ProofObligation ob = make_obligation("obl-false-cmp", prop);
  ProofCertificate cert = make_cert(
      ob.obligation_id, {make_step(1, ProofRule::IntCompareEval, prop)}, 1);
  ASSERT_TRUE(checker.verify(ob, cert).status == ProofStatus::Disproven);
}

TEST(NveProofChecker, UnsoundIntervalEntailsRejected) {
  ProofChecker checker;
  Proposition wide = Proposition::make_in_range("x", 0, 10);
  Proposition narrow = Proposition::make_in_range("x", 2, 8);
  ProofObligation ob = make_obligation("obl-bad-ie", narrow);
  ProofCertificate cert = make_cert(
      ob.obligation_id,
      {make_step(1, ProofRule::Assumption, wide, {}, "wide_x"),
       make_step(2, ProofRule::IntervalEntails, narrow, {1})},
      2);
  cert.declared_assumptions = {"wide_x"};
  ASSERT_TRUE(checker.verify(ob, cert).status ==
              ProofStatus::InvalidCertificate);
}

TEST(NveProofChecker, UnsoundIntervalCompareRejected) {
  ProofChecker checker;
  Proposition range = Proposition::make_in_range("x", 0, 10);
  Proposition cmp = Proposition::make_binary(
      PropKind::Gt, Proposition::make_var("x"), Proposition::make_int(5));
  ProofObligation ob = make_obligation("obl-bad-ic", cmp);
  ProofCertificate cert = make_cert(
      ob.obligation_id,
      {make_step(1, ProofRule::Assumption, range, {}, "range_x"),
       make_step(2, ProofRule::IntervalCompare, cmp, {1})},
      2);
  cert.declared_assumptions = {"range_x"};
  ASSERT_TRUE(checker.verify(ob, cert).status ==
              ProofStatus::InvalidCertificate);
}

TEST(NveProofChecker, ForwardPremiseReferenceRejected) {
  ProofChecker checker;
  Proposition t = Proposition::make_bool(true);
  Proposition conj = Proposition::make_binary(PropKind::And, t, t);
  ProofObligation ob = make_obligation("obl-fwd", conj);
  // Step 1 references step 2 which appears later.
  ProofCertificate cert = make_cert(
      ob.obligation_id,
      {make_step(1, ProofRule::AndIntro, conj, {2, 2}),
       make_step(2, ProofRule::TrueIntro, t)},
      1);
  ASSERT_TRUE(checker.verify(ob, cert).status ==
              ProofStatus::InvalidCertificate);
}

TEST(NveProofChecker, DuplicateStepIdRejected) {
  ProofChecker checker;
  Proposition t = Proposition::make_bool(true);
  ProofObligation ob = make_obligation("obl-dup", t);
  ProofCertificate cert = make_cert(
      ob.obligation_id,
      {make_step(1, ProofRule::TrueIntro, t),
       make_step(1, ProofRule::TrueIntro, t)},
      1);
  ASSERT_TRUE(checker.verify(ob, cert).status ==
              ProofStatus::InvalidCertificate);
}

TEST(NveProofChecker, WrongFormatVersionRejected) {
  ProofChecker checker;
  Proposition t = Proposition::make_bool(true);
  ProofObligation ob = make_obligation("obl-ver", t);
  ProofCertificate cert =
      make_cert(ob.obligation_id, {make_step(1, ProofRule::TrueIntro, t)}, 1);
  cert.format_version = "NVE-PROOF-V99";
  ASSERT_TRUE(checker.verify(ob, cert).status ==
              ProofStatus::InvalidCertificate);
}

TEST(NveProofChecker, ObligationIdMismatchRejected) {
  ProofChecker checker;
  Proposition t = Proposition::make_bool(true);
  ProofObligation ob = make_obligation("obl-A", t);
  ProofCertificate cert =
      make_cert("obl-B", {make_step(1, ProofRule::TrueIntro, t)}, 1);
  ASSERT_TRUE(checker.verify(ob, cert).status ==
              ProofStatus::InvalidCertificate);
}

TEST(NveProofChecker, MissingDependencyRefUnproven) {
  ProofChecker checker;
  Proposition prop = Proposition::make_bool(true);
  ProofObligation ob = make_obligation("obl-miss-dep", prop);
  ProofCertificate cert = make_cert(
      ob.obligation_id,
      {make_step(1, ProofRule::DependencyRef, prop, {}, "missing-lemma", 0,
                 prop.sha256())},
      1);
  cert.dependencies = {"missing-lemma"};

  TrustReport r = checker.verify(ob, cert);
  ASSERT_TRUE(r.status == ProofStatus::Unproven);
  ASSERT_EQ(r.unresolved_obligations.size(), static_cast<std::size_t>(1));
  ASSERT_EQ(r.unresolved_obligations[0], std::string("missing-lemma"));
}

TEST(NveProofChecker, TamperedDependencyRefHashRejected) {
  ProofChecker checker;
  Proposition prop = Proposition::make_bool(true);
  CheckerContext ctx;
  VerifiedDependency dep;
  dep.obligation_id = "lemma-t";
  dep.prop_sha256 = sha256_hex("different-prop");
  dep.status = ProofStatus::Proven;
  ctx.dependencies.emplace(dep.obligation_id, dep);

  ProofObligation ob = make_obligation("obl-bad-dephash", prop);
  ProofCertificate cert = make_cert(
      ob.obligation_id,
      {make_step(1, ProofRule::DependencyRef, prop, {}, "lemma-t", 0,
                 prop.sha256())},
      1);
  cert.dependencies = {"lemma-t"};
  ASSERT_TRUE(checker.verify(ob, cert, ctx).status ==
              ProofStatus::InvalidCertificate);
}

TEST(NveProofChecker, CyclicDependencyGraphRejected) {
  ProofChecker checker;
  Proposition prop = Proposition::make_bool(true);

  CheckerContext ctx;
  VerifiedDependency a{"dep-a", prop.sha256(), ProofStatus::Proven, {"dep-b"}};
  VerifiedDependency b{"dep-b", prop.sha256(), ProofStatus::Proven, {"dep-a"}};
  ctx.dependencies.emplace(a.obligation_id, a);
  ctx.dependencies.emplace(b.obligation_id, b);

  ProofObligation ob = make_obligation("obl-cyc", prop);
  ProofCertificate cert = make_cert(
      ob.obligation_id,
      {make_step(1, ProofRule::DependencyRef, prop, {}, "dep-a", 0,
                 prop.sha256())},
      1);
  cert.dependencies = {"dep-a"};
  ASSERT_TRUE(checker.verify(ob, cert, ctx).status ==
              ProofStatus::InvalidCertificate);
}

TEST(NveProofChecker, StrictAllowlistRejectsUndeclared) {
  ProofChecker checker;
  Proposition p = Proposition::make_var("P");
  ProofObligation ob = make_obligation("obl-allow", p);

  // Strict assumption allowlist rejects assumption not in allowed_assumptions.
  {
    CheckerContext ctx;
    ctx.require_explicit_assumption_allowlist = true;
    ProofCertificate cert = make_cert(
        ob.obligation_id,
        {make_step(1, ProofRule::Assumption, p, {}, "sneaky_assump")}, 1);
    cert.declared_assumptions = {"sneaky_assump"};
    ASSERT_TRUE(checker.verify(ob, cert, ctx).status ==
                ProofStatus::InvalidCertificate);
  }

  // Strict axiom allowlist rejects axiom not in allowed_axioms.
  {
    CheckerContext ctx;
    ctx.require_explicit_axiom_allowlist = true;
    ProofCertificate cert = make_cert(
        ob.obligation_id,
        {make_step(1, ProofRule::Axiom, p, {}, "sneaky_axiom")}, 1);
    cert.declared_axioms = {"sneaky_axiom"};
    ASSERT_TRUE(checker.verify(ob, cert, ctx).status ==
                ProofStatus::InvalidCertificate);
  }
}

TEST(NveProofChecker, ResourceLimitsAndConclusionMismatch) {
  ProofChecker checker;
  Proposition t = Proposition::make_bool(true);
  Proposition f = Proposition::make_bool(false);

  // max_steps exceeded.
  {
    ProofObligation ob = make_obligation("obl-lim-steps", t);
    ProofCertificate cert = make_cert(
        ob.obligation_id,
        {make_step(1, ProofRule::TrueIntro, t),
         make_step(2, ProofRule::TrueIntro, t)},
        2);
    CheckerLimits lim;
    lim.max_steps = 1;
    ASSERT_TRUE(checker.verify(ob, cert, {}, lim).status ==
                ProofStatus::ResourceLimit);
  }

  // max_prop_depth exceeded.
  {
    Proposition deep = make_deep_not(10);
    ProofObligation ob = make_obligation("obl-lim-depth", deep);
    ProofCertificate cert = make_cert(
        ob.obligation_id,
        {make_step(1, ProofRule::Assumption, deep, {}, "h")}, 1);
    cert.declared_assumptions = {"h"};
    CheckerLimits lim;
    lim.max_prop_depth = 5;
    ASSERT_TRUE(checker.verify(ob, cert, {}, lim).status ==
                ProofStatus::ResourceLimit);
  }

  // Conclusion mismatch.
  {
    ProofObligation ob = make_obligation("obl-mismatch", f);
    ProofCertificate cert =
        make_cert(ob.obligation_id, {make_step(1, ProofRule::TrueIntro, t)}, 1);
    ASSERT_TRUE(checker.verify(ob, cert).status ==
                ProofStatus::InvalidCertificate);
  }
}

// ============================================================================
// 5. ProofSerializer — Round-Trip, Tampering, Limits, Malformed Inputs
// ============================================================================

TEST(NveProofSerializer, RoundTripPropositionAndObligation) {
  Proposition prop = Proposition::make_binary(
      PropKind::Implies,
      Proposition::make_in_range("idx", 0, 99),
      Proposition::make_binary(PropKind::Ge, Proposition::make_var("idx"),
                               Proposition::make_int(0)));

  std::string err;
  Proposition parsed_prop;
  const std::string sp = serialize_proposition(prop);
  ASSERT_TRUE(deserialize_proposition(sp, parsed_prop, 64, err));
  ASSERT_TRUE(parsed_prop.equals(prop));

  ProofObligation ob = make_obligation("obl-ser-1", prop);
  ob.source_file = "dir/file with spaces.nrqba";
  ob.dependency_ids = {"dep-1", "dep-2"};
  ProofObligation parsed_ob;
  const std::string so = serialize_obligation(ob);
  ASSERT_TRUE(deserialize_obligation(so, parsed_ob, {}, err));
  ASSERT_EQ(parsed_ob.obligation_id, ob.obligation_id);
  ASSERT_EQ(parsed_ob.source_file, ob.source_file);
  ASSERT_EQ(parsed_ob.dependency_ids.size(), static_cast<std::size_t>(2));
  ASSERT_TRUE(parsed_ob.proposition.equals(prop));
}

TEST(NveProofSerializer, RoundTripCertificateAndBundle) {
  Proposition prop = Proposition::make_binary(
      PropKind::Eq, Proposition::make_var("k"), Proposition::make_var("k"));
  ProofObligation ob = make_obligation("obl-bundle", prop);
  ProofCertificate cert =
      make_cert(ob.obligation_id, {make_step(1, ProofRule::Refl, prop)}, 1);

  std::string err;
  ProofCertificate parsed_cert;
  const std::string sc = serialize_certificate(cert);
  ASSERT_TRUE(deserialize_certificate(sc, parsed_cert, {}, err) ==
              ProofStatus::Proven);
  ASSERT_EQ(parsed_cert.obligation_id, cert.obligation_id);
  ASSERT_EQ(parsed_cert.steps.size(), static_cast<std::size_t>(1));

  // Bundle round-trip and independent verification via ProofChecker.
  const std::string bundle = serialize_bundle(ob, cert);
  ProofObligation b_ob;
  ProofCertificate b_cert;
  ASSERT_TRUE(deserialize_bundle(bundle, b_ob, b_cert, {}, err) ==
              ProofStatus::Proven);
  ProofChecker checker;
  ASSERT_TRUE(checker.verify(b_ob, b_cert).status == ProofStatus::Proven);
}

TEST(NveProofSerializer, TamperedCertificateByteFailsIntegrity) {
  Proposition prop = Proposition::make_bool(true);
  ProofObligation ob = make_obligation("obl-tamper", prop);
  ProofCertificate cert =
      make_cert(ob.obligation_id, {make_step(1, ProofRule::TrueIntro, prop)}, 1);

  std::string serialized = serialize_certificate(cert);
  const std::size_t pos = serialized.find("obl-tamper");
  ASSERT_TRUE(pos != std::string::npos);
  serialized[pos] = 'X';

  std::string err;
  ProofCertificate parsed;
  ASSERT_TRUE(deserialize_certificate(serialized, parsed, {}, err) ==
              ProofStatus::InvalidCertificate);
}

TEST(NveProofSerializer, OversizedCertificateHitsResourceLimit) {
  Proposition prop = Proposition::make_bool(true);
  ProofCertificate cert =
      make_cert("obl-big", {make_step(1, ProofRule::TrueIntro, prop)}, 1);
  const std::string serialized = serialize_certificate(cert);

  CheckerLimits lim;
  lim.max_cert_bytes = serialized.size() - 1;
  std::string err;
  ProofCertificate parsed;
  ASSERT_TRUE(deserialize_certificate(serialized, parsed, lim, err) ==
              ProofStatus::ResourceLimit);
}

TEST(NveProofSerializer, DeeplyNestedPropositionHitsResourceLimit) {
  Proposition deep = make_deep_not(20);
  const std::string sp = serialize_proposition(deep);

  std::string err;
  Proposition parsed;
  ASSERT_TRUE(!deserialize_proposition(sp, parsed, 8, err));

  ProofCertificate cert =
      make_cert("obl-deep-ser", {make_step(1, ProofRule::Assumption, deep, {}, "d")}, 1);
  cert.declared_assumptions = {"d"};
  const std::string sc = serialize_certificate(cert);
  CheckerLimits lim;
  lim.max_prop_depth = 8;
  ProofCertificate parsed_cert;
  ASSERT_TRUE(deserialize_certificate(sc, parsed_cert, lim, err) ==
              ProofStatus::ResourceLimit);
}

TEST(NveProofSerializer, MalformedVersionDuplicateStepAndTrailingGarbageRejected) {
  Proposition prop = Proposition::make_bool(true);
  std::string err;
  ProofCertificate parsed;

  // Unknown version.
  {
    std::string bad = serialize_certificate(
        make_cert("obl-v", {make_step(1, ProofRule::TrueIntro, prop)}, 1));
    const std::size_t pos = bad.find("NVE-PROOF-V1");
    ASSERT_TRUE(pos != std::string::npos);
    bad.replace(pos, 12, "NVE-PROOF-V2");
    ASSERT_TRUE(deserialize_certificate(bad, parsed, {}, err) ==
                ProofStatus::InvalidCertificate);
  }

  // Duplicate step ID.
  {
    ProofCertificate dup = make_cert(
        "obl-dup-s",
        {make_step(1, ProofRule::TrueIntro, prop),
         make_step(1, ProofRule::TrueIntro, prop)},
        1);
    const std::string s = serialize_certificate(dup);
    ASSERT_TRUE(deserialize_certificate(s, parsed, {}, err) ==
                ProofStatus::InvalidCertificate);
  }

  // Trailing garbage.
  {
    std::string good = serialize_certificate(
        make_cert("obl-trail", {make_step(1, ProofRule::TrueIntro, prop)}, 1));
    good += "GARBAGE\n";
    ASSERT_TRUE(deserialize_certificate(good, parsed, {}, err) ==
                ProofStatus::InvalidCertificate);
  }
}

// ============================================================================
// 6. ProofCache & DependencyGraph
// ============================================================================

TEST(NveProofCache, CycleDetectionFindsTwoNodeCycle) {
  DependencyGraph g;
  g.upsert({"a", sha256_hex("a"), {"b"}});
  g.upsert({"b", sha256_hex("b"), {"a"}});

  std::vector<std::string> cycle;
  ASSERT_TRUE(g.has_cycle(cycle));
  ASSERT_TRUE(cycle.size() >= 2);
}

TEST(NveProofCache, TransitiveDependentsSorted) {
  DependencyGraph g;
  g.upsert({"base", sha256_hex("base"), {}});
  g.upsert({"z_mid", sha256_hex("z_mid"), {"base"}});
  g.upsert({"a_mid", sha256_hex("a_mid"), {"base"}});
  g.upsert({"top", sha256_hex("top"), {"z_mid"}});
  g.upsert({"unrelated", sha256_hex("unrelated"), {}});

  const std::vector<std::string> deps = g.transitive_dependents("base");
  ASSERT_EQ(deps.size(), static_cast<std::size_t>(3));
  ASSERT_EQ(deps[0], std::string("a_mid"));
  ASSERT_EQ(deps[1], std::string("top"));
  ASSERT_EQ(deps[2], std::string("z_mid"));
}

TEST(NveProofCache, CacheHitAndSelectiveInvalidation) {
  DependencyGraph g;
  g.upsert({"base", sha256_hex("base"), {}});
  g.upsert({"derived", sha256_hex("derived"), {"base"}});
  g.upsert({"independent", sha256_hex("independent"), {}});

  ProofCache cache;
  ProofCacheKey k_base{"base", sha256_hex("pb"), sha256_hex("cb"),
                       g.dependency_fingerprint("base")};
  ProofCacheKey k_derived{"derived", sha256_hex("pd"), sha256_hex("cd"),
                          g.dependency_fingerprint("derived")};
  ProofCacheKey k_indep{"independent", sha256_hex("pi"), sha256_hex("ci"),
                        g.dependency_fingerprint("independent")};

  cache.store(k_base, ProofStatus::Proven, ProofChecker::kCheckerId);
  cache.store(k_derived, ProofStatus::Proven, ProofChecker::kCheckerId);
  cache.store(k_indep, ProofStatus::Proven, ProofChecker::kCheckerId);

  ProofStatus st = ProofStatus::Unproven;
  ASSERT_TRUE(cache.lookup(k_derived, st));
  ASSERT_TRUE(st == ProofStatus::Proven);

  const std::size_t removed = cache.invalidate_with_dependents(g, "base");
  ASSERT_EQ(removed, static_cast<std::size_t>(2));
  ASSERT_TRUE(!cache.lookup(k_base, st));
  ASSERT_TRUE(!cache.lookup(k_derived, st));
  // Unaffected entry is preserved.
  ASSERT_TRUE(cache.lookup(k_indep, st));
  ASSERT_TRUE(st == ProofStatus::Proven);
}

TEST(NveProofCache, StrictRecheckBypassesHit) {
  ProofCache cache;
  ProofCacheKey key{"obl-1", sha256_hex("p"), sha256_hex("c"),
                    sha256_hex("d")};
  cache.store(key, ProofStatus::Proven, ProofChecker::kCheckerId);

  ProofStatus st = ProofStatus::Unproven;
  ASSERT_TRUE(cache.lookup(key, st, false));
  ASSERT_TRUE(!cache.lookup(key, st, true));
}

TEST(NveProofCache, NeverStoresInvalidOrResourceLimit) {
  ProofCache cache;
  ProofCacheKey k1{"obl-inv", sha256_hex("p1"), sha256_hex("c1"),
                   sha256_hex("d1")};
  ProofCacheKey k2{"obl-lim", sha256_hex("p2"), sha256_hex("c2"),
                   sha256_hex("d2")};
  cache.store(k1, ProofStatus::InvalidCertificate, ProofChecker::kCheckerId);
  cache.store(k2, ProofStatus::ResourceLimit, ProofChecker::kCheckerId);
  ASSERT_EQ(cache.size(), static_cast<std::size_t>(0));
}

TEST(NveProofCache, SerializeRoundTripAndTamperRejection) {
  ProofCache cache;
  ProofCacheKey key{"obl-ser", sha256_hex("p"), sha256_hex("c"),
                    sha256_hex("d")};
  cache.store(key, ProofStatus::Proven, ProofChecker::kCheckerId);

  const std::string data = cache.serialize();
  ProofCache loaded;
  std::string err;
  ASSERT_TRUE(loaded.deserialize(data, err));
  ProofStatus st = ProofStatus::Unproven;
  ASSERT_TRUE(loaded.lookup(key, st));
  ASSERT_TRUE(st == ProofStatus::Proven);

  // Tamper with a byte inside the serialized cache.
  std::string tampered = data;
  const std::size_t pos = tampered.find("obl-ser");
  ASSERT_TRUE(pos != std::string::npos);
  tampered[pos] = 'Z';
  ProofCache rejected;
  ASSERT_TRUE(!rejected.deserialize(tampered, err));
}

// ============================================================================
// 7. ProofGenerator & Untrusted AI Candidate Boundary
// ============================================================================

TEST(NveProofGenerator, ObligationFromNveStableIdIndependentOfNumericId) {
  nirq::nve::Obligation ob1;
  ob1.id = 1;
  ob1.kind = nirq::nve::ObligationKind::Require;
  ob1.function_symbol = "foo";
  ob1.function_name = "foo";
  ob1.source_text = "true";
  ob1.location.file = "test.nrqba";
  ob1.location.line = 12;
  ob1.location.column = 4;

  nirq::nve::Obligation ob2 = ob1;
  ob2.id = 99999;

  ProofObligation p1 = obligation_from_nve(ob1);
  ProofObligation p2 = obligation_from_nve(ob2);
  ASSERT_EQ(p1.obligation_id, p2.obligation_id);
  ASSERT_EQ(p1.spec_sha256, p2.spec_sha256);
  ASSERT_EQ(p1.origin_kind, std::string("nve-contract"));
}

TEST(NveProofGenerator, AiAdapterNeverTrustsAnyGenerator) {
  ASSERT_TRUE(!AiCandidateAdapter::is_trusted_generator("nirqoba"));
  ASSERT_TRUE(!AiCandidateAdapter::is_trusted_generator("trusted"));
  ASSERT_TRUE(!AiCandidateAdapter::is_trusted_generator("untrusted-ai"));
  ASSERT_TRUE(!AiCandidateAdapter::is_trusted_generator(""));
}

TEST(NveProofGenerator, AiAdapterSanitizesAndCheckerRejectsInvalidCandidate) {
  Proposition prop = Proposition::make_bool(false);
  ProofObligation ob = make_obligation("obl-ai-bad", prop);

  CandidateSubmission sub;
  sub.generator_kind = "trusted-super-ai";
  sub.claimed_proven = true;
  sub.confidence_score = 1.0;
  sub.requested_assumptions = {"magic"};
  sub.certificate = make_cert(
      ob.obligation_id,
      {make_step(1, ProofRule::TrueIntro, Proposition::make_bool(true))}, 1);
  sub.certificate.declared_assumptions = {"self-authorized:magic", "ok_assump"};
  sub.certificate.declared_axioms = {"trusted:fake_axiom", "ok_axiom"};

  ProofCertificate sanitized = AiCandidateAdapter::sanitize_candidate(sub);
  ASSERT_TRUE(sanitized.generator_kind.rfind("untrusted-", 0) == 0);
  ASSERT_TRUE(sanitized.declared_assumptions.empty());
  ASSERT_TRUE(sanitized.declared_axioms.empty());
  ASSERT_TRUE(sanitized.integrity_sha256.empty());

  ProofChecker checker;
  TrustReport r = checker.verify(ob, sanitized);
  ASSERT_TRUE(r.status != ProofStatus::Proven);
  ASSERT_TRUE(!r.generator_trusted);
}

TEST(NveProofGenerator, AiCandidateAssumptionsRequireHostAuthorization) {
  ProofChecker checker;
  Proposition p = Proposition::make_var("P");
  ProofObligation ob = make_obligation("obl-ai-assumption", p);

  CandidateSubmission sub;
  sub.generator_kind = "untrusted-ai";
  sub.claimed_proven = true;
  sub.confidence_score = 1.0;
  sub.requested_assumptions = {"magic"};
  sub.certificate = make_cert(
      ob.obligation_id,
      {make_step(1, ProofRule::Assumption, p, {}, "ai_assumption")}, 1);
  sub.certificate.declared_assumptions = {"ai_assumption"};
  sub.certificate.declared_axioms = {"ai_axiom"};

  ProofCertificate sanitized = AiCandidateAdapter::sanitize_candidate(sub);
  ASSERT_TRUE(sanitized.declared_assumptions.empty());
  ASSERT_TRUE(sanitized.declared_axioms.empty());

  // Without host authorization the AI candidate cannot self-authorize P.
  ASSERT_TRUE(checker.verify(ob, sanitized).status ==
              ProofStatus::InvalidCertificate);

  // A host-supplied CheckerContext allowlist is the only authorization path.
  CheckerContext ctx;
  ctx.require_explicit_assumption_allowlist = true;
  ctx.allowed_assumptions.insert("ai_assumption");
  TrustReport r = checker.verify(ob, sanitized, ctx);
  ASSERT_TRUE(r.status == ProofStatus::Proven);
  ASSERT_EQ(r.trusted_assumptions.size(), static_cast<std::size_t>(1));
  ASSERT_EQ(r.trusted_assumptions[0], std::string("ai_assumption"));
  ASSERT_TRUE(!r.generator_trusted);

  // The requested assumption and confidence/claimed flags changed nothing.
  ASSERT_TRUE(checker.verify(ob, sanitized).status ==
              ProofStatus::InvalidCertificate);
  CheckerContext strict_ctx;
  strict_ctx.require_explicit_assumption_allowlist = true;
  ASSERT_TRUE(checker.verify(ob, sanitized, strict_ctx).status ==
              ProofStatus::InvalidCertificate);
}

TEST(NveProofGenerator, SimpleCertificateBuilderVerifiedByChecker) {
  ProofChecker checker;

  // build_true_intro
  {
    ProofObligation ob =
        make_obligation("obl-b-true", Proposition::make_bool(true));
    ProofCertificate cert = SimpleCertificateBuilder::build_true_intro(ob);
    ASSERT_TRUE(cert.generator_kind == "nirqoba-builder-untrusted");
    ASSERT_TRUE(checker.verify(ob, cert).status == ProofStatus::Proven);
  }

  // build_refl
  {
    Proposition eq = Proposition::make_binary(
        PropKind::Eq, Proposition::make_var("v"), Proposition::make_var("v"));
    ProofObligation ob = make_obligation("obl-b-refl", eq);
    ProofCertificate cert = SimpleCertificateBuilder::build_refl(ob);
    ASSERT_TRUE(checker.verify(ob, cert).status == ProofStatus::Proven);
  }

  // build_int_compare_eval
  {
    Proposition lt = Proposition::make_binary(
        PropKind::Lt, Proposition::make_int(3), Proposition::make_int(9));
    ProofObligation ob = make_obligation("obl-b-cmp", lt);
    ProofCertificate cert =
        SimpleCertificateBuilder::build_int_compare_eval(ob);
    ASSERT_TRUE(checker.verify(ob, cert).status == ProofStatus::Proven);
  }

  // build_interval_compare (single ranged variable premise)
  {
    Proposition ge = Proposition::make_binary(
        PropKind::Ge, Proposition::make_var("x"), Proposition::make_int(5));
    ProofObligation ob = make_obligation("obl-b-icmp", ge);
    ProofCertificate cert = SimpleCertificateBuilder::build_interval_compare(
        ob, Proposition::make_in_range("x", 5, 10));
    TrustReport r = checker.verify(ob, cert);
    ASSERT_TRUE(r.status == ProofStatus::Proven);
    ASSERT_EQ(r.trusted_assumptions.size(), static_cast<std::size_t>(1));

    ProofObligation bad_ob = make_obligation(
        "obl-b-icmp-bad",
        Proposition::make_binary(PropKind::Gt, Proposition::make_var("x"),
                                 Proposition::make_int(5)));
    ProofCertificate bad_cert = SimpleCertificateBuilder::build_interval_compare(
        bad_ob, Proposition::make_in_range("x", 0, 10));
    ASSERT_TRUE(checker.verify(bad_ob, bad_cert).status ==
                ProofStatus::InvalidCertificate);
  }
}

TEST(NveProofIR, QuantifiedPropositionCanonicalAndRoundTrip) {
  Proposition body = Proposition::make_binary(
      PropKind::Lt, Proposition::make_var("n"), Proposition::make_int(5));
  Proposition forall;
  forall.kind = PropKind::ForAll;
  forall.name = "n";
  forall.children.push_back(body);
  Proposition exists;
  exists.kind = PropKind::Exists;
  exists.name = "n";
  exists.children.push_back(body);

  ASSERT_TRUE(forall.canonical_string() != exists.canonical_string());
  ASSERT_TRUE(forall.sha256() != exists.sha256());
  ASSERT_TRUE(!forall.equals(exists));

  std::string err;
  Proposition parsed;
  ASSERT_TRUE(deserialize_proposition(serialize_proposition(forall), parsed, 16, err));
  ASSERT_TRUE(parsed.equals(forall));
  ASSERT_TRUE(deserialize_proposition(serialize_proposition(exists), parsed, 16, err));
  ASSERT_TRUE(parsed.equals(exists));
}

TEST(NveProofChecker, OrElimAndNotRules) {
  ProofChecker checker;
  Proposition p = Proposition::make_var("P");
  Proposition q = Proposition::make_var("Q");
  Proposition r = Proposition::make_var("R");

  // OrElim: Or(P,Q), P->R, Q->R |- R.
  {
    Proposition or_pq = Proposition::make_binary(PropKind::Or, p, q);
    Proposition p_imp_r = Proposition::make_binary(PropKind::Implies, p, r);
    Proposition q_imp_r = Proposition::make_binary(PropKind::Implies, q, r);
    ProofObligation ob = make_obligation("obl-or-elim", r);
    ProofCertificate cert = make_cert(
        ob.obligation_id,
        {make_step(1, ProofRule::Assumption, or_pq, {}, "or_pq"),
         make_step(2, ProofRule::Assumption, p_imp_r, {}, "p_imp_r"),
         make_step(3, ProofRule::Assumption, q_imp_r, {}, "q_imp_r"),
         make_step(4, ProofRule::OrElim, r, {1, 2, 3})},
        4);
    cert.declared_assumptions = {"or_pq", "p_imp_r", "q_imp_r"};
    TrustReport report = checker.verify(ob, cert);
    ASSERT_TRUE(report.status == ProofStatus::Proven);
    ASSERT_EQ(report.trusted_assumptions.size(), static_cast<std::size_t>(3));
  }

  // NotIntro: Implies(P, false) |- Not(P); discharging P leaves only f open.
  {
    Proposition falsity = Proposition::make_bool(false);
    Proposition p_imp_false = Proposition::make_binary(PropKind::Implies, p, falsity);
    Proposition not_p = Proposition::make_not(p);
    ProofObligation ob = make_obligation("obl-not-intro", not_p);
    ProofCertificate cert = make_cert(
        ob.obligation_id,
        {make_step(1, ProofRule::Assumption, p, {}, "p_hyp"),
         make_step(2, ProofRule::Assumption, falsity, {}, "f_hyp"),
         make_step(3, ProofRule::ImpliesIntro, p_imp_false, {2}, "", 1),
         make_step(4, ProofRule::NotIntro, not_p, {3})},
        4);
    cert.declared_assumptions = {"p_hyp", "f_hyp"};
    TrustReport report = checker.verify(ob, cert);
    ASSERT_TRUE(report.status == ProofStatus::Proven);
    ASSERT_EQ(report.trusted_assumptions.size(), static_cast<std::size_t>(1));
    ASSERT_EQ(report.trusted_assumptions[0], std::string("f_hyp"));
  }

  // NotElim: Not(P), P |- false.
  {
    Proposition falsity = Proposition::make_bool(false);
    Proposition not_p = Proposition::make_not(p);
    ProofObligation ob = make_obligation("obl-not-elim", falsity);
    ProofCertificate cert = make_cert(
        ob.obligation_id,
        {make_step(1, ProofRule::Assumption, not_p, {}, "not_p"),
         make_step(2, ProofRule::Assumption, p, {}, "p"),
         make_step(3, ProofRule::NotElim, falsity, {1, 2})},
        3);
    cert.declared_assumptions = {"not_p", "p"};
    ASSERT_TRUE(checker.verify(ob, cert).status == ProofStatus::Proven);
  }
}

TEST(NveProofChecker, IntCompareEvalRefutationSoundness) {
  ProofChecker checker;
  Proposition false_cmp = Proposition::make_binary(
      PropKind::Lt, Proposition::make_int(10), Proposition::make_int(3));
  Proposition not_false_cmp = Proposition::make_not(false_cmp);

  // Proving Not(cmp) for a false comparison is valid.
  {
    ProofObligation ob = make_obligation("obl-not-false-cmp", not_false_cmp);
    ProofCertificate cert = make_cert(
        ob.obligation_id,
        {make_step(1, ProofRule::IntCompareEval, not_false_cmp)}, 1);
    ASSERT_TRUE(checker.verify(ob, cert).status == ProofStatus::Proven);
  }

  // Not(cmp) for a false cmp directly refutes obligation cmp.
  {
    ProofObligation ob = make_obligation("obl-refute-via-not", false_cmp);
    ProofCertificate cert = make_cert(
        ob.obligation_id,
        {make_step(1, ProofRule::IntCompareEval, not_false_cmp)}, 1);
    ASSERT_TRUE(checker.verify(ob, cert).status == ProofStatus::Disproven);
  }

  // A false comparison cannot prove Not(cmp) when cmp actually holds.
  {
    Proposition true_cmp = Proposition::make_binary(
        PropKind::Lt, Proposition::make_int(3), Proposition::make_int(10));
    Proposition not_true_cmp = Proposition::make_not(true_cmp);
    ProofObligation ob = make_obligation("obl-not-true-cmp", not_true_cmp);
    ProofCertificate cert = make_cert(
        ob.obligation_id,
        {make_step(1, ProofRule::IntCompareEval, not_true_cmp)}, 1);
    ASSERT_TRUE(checker.verify(ob, cert).status ==
                ProofStatus::InvalidCertificate);
  }

  // A false unused intermediate comparison must not turn a proof into Disproven.
  {
    Proposition truth = Proposition::make_bool(true);
    ProofObligation ob = make_obligation("obl-unused-false-cmp", truth);
    ProofCertificate cert = make_cert(
        ob.obligation_id,
        {make_step(1, ProofRule::IntCompareEval, false_cmp),
         make_step(2, ProofRule::TrueIntro, truth)},
        2);
    ASSERT_TRUE(checker.verify(ob, cert).status ==
                ProofStatus::InvalidCertificate);
  }
}

TEST(NveProofChecker, UnsupportedQuantifiedAndMalformedPropositions) {
  ProofChecker checker;
  Proposition truth = Proposition::make_bool(true);
  Proposition quantified;
  quantified.kind = PropKind::ForAll;
  quantified.name = "n";
  quantified.children.push_back(truth);

  // Unsupported obligation returns Unsupported even with a well-formed cert.
  {
    ProofObligation ob = make_obligation("obl-unsupported-ob", quantified);
    ProofCertificate cert = make_cert(
        ob.obligation_id,
        {make_step(1, ProofRule::TrueIntro, truth)}, 1);
    ASSERT_TRUE(checker.verify(ob, cert).status == ProofStatus::Unsupported);
  }

  // Unsupported step conclusion is also classified as Unsupported.
  {
    ProofObligation ob = make_obligation("obl-unsupported-step", truth);
    ProofCertificate cert = make_cert(
        ob.obligation_id,
        {make_step(1, ProofRule::Assumption, quantified, {}, "q")}, 1);
    cert.declared_assumptions = {"q"};
    ASSERT_TRUE(checker.verify(ob, cert).status == ProofStatus::Unsupported);
  }

  // Iff is representable but has no kernel rules, so it is Unsupported.
  {
    Proposition iff = Proposition::make_binary(PropKind::Iff, truth, truth);
    ProofObligation ob = make_obligation("obl-unsupported-iff", iff);
    ProofCertificate cert = make_cert(
        ob.obligation_id,
        {make_step(1, ProofRule::TrueIntro, truth)}, 1);
    ASSERT_TRUE(checker.verify(ob, cert).status == ProofStatus::Unsupported);
  }

  // Malformed proposition (empty variable name) is InvalidCertificate.
  {
    Proposition malformed;
    malformed.kind = PropKind::Var;
    malformed.name.clear();
    ProofObligation ob = make_obligation("obl-malformed", malformed);
    ProofCertificate cert = make_cert(
        ob.obligation_id,
        {make_step(1, ProofRule::TrueIntro, truth)}, 1);
    ASSERT_TRUE(checker.verify(ob, cert).status ==
                ProofStatus::InvalidCertificate);
  }
}

TEST(NveProofChecker, DependencyDeclarationsAndStatusMapping) {
  ProofChecker checker;
  Proposition prop = Proposition::make_bool(true);
  const std::string hash = prop.sha256();
  ProofObligation ob = make_obligation("obl-dep-status", prop);
  ProofCertificate cert = make_cert(
      ob.obligation_id,
      {make_step(1, ProofRule::DependencyRef, prop, {}, "lemma", 0, hash)}, 1);

  // Referenced dependency must be declared by the certificate.
  {
    CheckerContext ctx;
    ctx.dependencies.emplace(
        "lemma", VerifiedDependency{"lemma", hash, ProofStatus::Proven, {}});
    ASSERT_TRUE(checker.verify(ob, cert, ctx).status ==
                ProofStatus::InvalidCertificate);
  }

  cert.dependencies = {"lemma"};
  // Unproven dependency leaves the obligation Unproven.
  {
    CheckerContext ctx;
    ctx.dependencies.emplace(
        "lemma", VerifiedDependency{"lemma", hash, ProofStatus::Unproven, {}});
    TrustReport r = checker.verify(ob, cert, ctx);
    ASSERT_TRUE(r.status == ProofStatus::Unproven);
    ASSERT_EQ(r.unresolved_obligations.size(), static_cast<std::size_t>(1));
  }
  // Unsupported dependency maps to Unsupported.
  {
    CheckerContext ctx;
    ctx.dependencies.emplace(
        "lemma", VerifiedDependency{"lemma", hash, ProofStatus::Unsupported, {}});
    ASSERT_TRUE(checker.verify(ob, cert, ctx).status == ProofStatus::Unsupported);
  }
}

TEST(NveProofChecker, TransitiveDependenciesMustBeProven) {
  ProofChecker checker;
  Proposition prop = Proposition::make_bool(true);
  const std::string hash = prop.sha256();
  ProofObligation ob = make_obligation("obl-transitive", prop);
  ProofCertificate cert = make_cert(
      ob.obligation_id,
      {make_step(1, ProofRule::DependencyRef, prop, {}, "parent", 0, hash)}, 1);
  cert.dependencies = {"parent"};

  // Parent claims Proven but its child is missing: reuse is Unproven.
  {
    CheckerContext ctx;
    ctx.dependencies.emplace(
        "parent", VerifiedDependency{"parent", hash, ProofStatus::Proven, {"child"}});
    TrustReport r = checker.verify(ob, cert, ctx);
    ASSERT_TRUE(r.status == ProofStatus::Unproven);
    ASSERT_TRUE(!r.unresolved_obligations.empty());
    ASSERT_EQ(r.unresolved_obligations[0], std::string("child"));
  }

  // Parent claims Proven while child is Unproven: reuse is Unproven.
  {
    CheckerContext ctx;
    ctx.dependencies.emplace(
        "parent", VerifiedDependency{"parent", hash, ProofStatus::Proven, {"child"}});
    ctx.dependencies.emplace(
        "child", VerifiedDependency{"child", hash, ProofStatus::Unproven, {}});
    TrustReport r = checker.verify(ob, cert, ctx);
    ASSERT_TRUE(r.status == ProofStatus::Unproven);
    ASSERT_EQ(r.unresolved_obligations.size(), static_cast<std::size_t>(1));
    ASSERT_EQ(r.unresolved_obligations[0], std::string("child"));
  }

  // Parent and child both independently Proven: dependency reference succeeds.
  {
    CheckerContext ctx;
    ctx.dependencies.emplace(
        "parent", VerifiedDependency{"parent", hash, ProofStatus::Proven, {"child"}});
    ctx.dependencies.emplace(
        "child", VerifiedDependency{"child", hash, ProofStatus::Proven, {}});
    TrustReport r = checker.verify(ob, cert, ctx);
    ASSERT_TRUE(r.status == ProofStatus::Proven);
    ASSERT_EQ(r.dependencies_used.size(), static_cast<std::size_t>(1));
  }
}

TEST(NveProofChecker, TrustReportListsOnlyConclusionDependencies) {
  ProofChecker checker;
  Proposition p = Proposition::make_var("P");
  Proposition truth = Proposition::make_bool(true);
  ProofObligation ob = make_obligation("obl-unused-premises", truth);
  ProofCertificate cert = make_cert(
      ob.obligation_id,
      {make_step(1, ProofRule::Assumption, p, {}, "unused_assumption"),
       make_step(2, ProofRule::Axiom, p, {}, "unused_axiom"),
       make_step(3, ProofRule::TrueIntro, truth)},
      3);
  cert.declared_assumptions = {"unused_assumption"};
  cert.declared_axioms = {"unused_axiom"};
  TrustReport r = checker.verify(ob, cert);
  ASSERT_TRUE(r.status == ProofStatus::Proven);
  ASSERT_TRUE(r.trusted_assumptions.empty());
  ASSERT_TRUE(r.trusted_axioms.empty());
  ASSERT_TRUE(r.dependencies_used.empty());
  ASSERT_TRUE(r.proposition.find("BoolConst") != std::string::npos);
  ASSERT_TRUE(r.spec_sha256 == ob.spec_sha256);
}

TEST(NveProofSerializer, DeterministicCanonicalRoundTrip) {
  Proposition range = Proposition::make_in_range("idx", 0, 99);
  Proposition prop = Proposition::make_binary(PropKind::Implies, range, range);
  ProofObligation ob = make_obligation("obl-det", prop);
  ob.source_file = "dir/file with spaces/na%C3%AFve.nrqba";
  ob.origin_kind = "manual";
  ob.dependency_ids = {"dep-1", "dep-2"};
  ob.spec_sha256 = prop.sha256();
  ProofCertificate cert = make_cert(
      ob.obligation_id,
      {make_step(1, ProofRule::Assumption, range, {}, "hyp with space"),
       make_step(2, ProofRule::ImpliesIntro, prop, {1}, "", 1)},
      2);
  cert.declared_assumptions = {"hyp with space"};
  cert.generator_kind = "det-generator";

  const std::string sc1 = serialize_certificate(cert);
  const std::string sc2 = serialize_certificate(cert);
  ASSERT_EQ(sc1, sc2);
  ProofCertificate parsed_cert;
  std::string err;
  ASSERT_TRUE(deserialize_certificate(sc1, parsed_cert, {}, err) == ProofStatus::Proven);
  ASSERT_EQ(serialize_certificate(parsed_cert), sc1);

  const std::string so1 = serialize_obligation(ob);
  ASSERT_EQ(serialize_obligation(ob), so1);
  ProofObligation parsed_ob;
  ASSERT_TRUE(deserialize_obligation(so1, parsed_ob, {}, err));
  ASSERT_EQ(serialize_obligation(parsed_ob), so1);

  const std::string sb1 = serialize_bundle(ob, cert);
  ASSERT_EQ(serialize_bundle(ob, cert), sb1);
  ProofObligation b_ob;
  ProofCertificate b_cert;
  ASSERT_TRUE(deserialize_bundle(sb1, b_ob, b_cert, {}, err) == ProofStatus::Proven);
  ASSERT_EQ(serialize_bundle(b_ob, b_cert), sb1);
  ProofChecker checker;
  ASSERT_TRUE(checker.verify(b_ob, b_cert).status == ProofStatus::Proven);
}

TEST(NveProofSerializer, RejectsNonCanonicalEncodingsAndIntegers) {
  std::string err;
  Proposition parsed;

  // Lowercase hex, encoded unreserved character, NUL/control, invalid UTF-8.
  ASSERT_TRUE(!deserialize_proposition("(Var a%2Db)", parsed, 64, err));
  ASSERT_TRUE(!deserialize_proposition("(Var a%2db)", parsed, 64, err));
  ASSERT_TRUE(!deserialize_proposition("(Var %00)", parsed, 64, err));
  ASSERT_TRUE(!deserialize_proposition("(Var %0A)", parsed, 64, err));
  ASSERT_TRUE(!deserialize_proposition("(Var %FF)", parsed, 64, err));
  ASSERT_TRUE(deserialize_proposition("(Var a%20b)", parsed, 64, err));
  ASSERT_TRUE(parsed.name == "a b");
  ASSERT_TRUE(deserialize_proposition("(Var ab)", parsed, 64, err));

  // Non-canonical or out-of-range integers.
  ASSERT_TRUE(!deserialize_proposition("(IntConst 01)", parsed, 64, err));
  ASSERT_TRUE(!deserialize_proposition("(IntConst +1)", parsed, 64, err));
  ASSERT_TRUE(!deserialize_proposition("(IntConst -0)", parsed, 64, err));
  ASSERT_TRUE(!deserialize_proposition(
      "(IntConst 999999999999999999999999999999)", parsed, 64, err));

  // Malformed quantifier (missing bound variable or body).
  ASSERT_TRUE(!deserialize_proposition("(ForAll n)", parsed, 64, err));
  ASSERT_TRUE(!deserialize_proposition("(Exists (BoolConst true))", parsed, 64, err));
}

TEST(NveProofSerializer, RejectsDuplicateListItemsAndImplausibleCounts) {
  Proposition prop = Proposition::make_bool(true);
  ProofObligation ob = make_obligation("obl-duplist", prop);
  ob.dependency_ids = {"dep-1", "dep-1"};
  std::string err;
  ProofObligation parsed_ob;
  ASSERT_TRUE(!deserialize_obligation(serialize_obligation(ob), parsed_ob, {}, err));

  // Huge counts are rejected as ResourceLimit before any reserve/allocation.
  ProofObligation big_ob = make_obligation("obl-bigcount", prop);
  std::string so = serialize_obligation(big_ob);
  const std::string key = "dependency_count=0";
  const std::size_t pos = so.find(key);
  ASSERT_TRUE(pos != std::string::npos);
  so.replace(pos, key.size(), "dependency_count=999999999999");
  ASSERT_TRUE(!deserialize_obligation(so, parsed_ob, {}, err));

  const std::string sc = serialize_certificate(
      make_cert("obl-bigstep", {make_step(1, ProofRule::TrueIntro, prop)}, 1));
  const std::string step_key = "step_count=1";
  const std::size_t step_pos = sc.find(step_key);
  ASSERT_TRUE(step_pos != std::string::npos);
  std::string bad = sc;
  bad.replace(step_pos, step_key.size(), "step_count=999999999999");
  // Re-sign the body so the parser reaches the count check.
  const std::size_t footer_pos = bad.rfind("integrity_sha256=");
  ASSERT_TRUE(footer_pos != std::string::npos);
  const std::string body = bad.substr(0, footer_pos);
  bad = body + "integrity_sha256=" + sha256_hex(body) + "\n";
  ProofCertificate parsed_cert;
  ASSERT_TRUE(deserialize_certificate(bad, parsed_cert, {}, err) ==
              ProofStatus::ResourceLimit);
}

TEST(NveProofCache, RejectsMalformedKeysUnknownCheckerAndHugeCache) {
  ProofCache cache;
  ProofCacheKey valid{"obl-valid", sha256_hex("p"), sha256_hex("c"),
                      sha256_hex("d")};
  ProofCacheKey bad_hash{"obl-bad", "not-a-sha256", sha256_hex("c"),
                         sha256_hex("d")};
  cache.store(bad_hash, ProofStatus::Proven, ProofChecker::kCheckerId);
  cache.store(valid, ProofStatus::Proven, "untrusted-checker");
  ASSERT_EQ(cache.size(), static_cast<std::size_t>(0));

  cache.store(valid, ProofStatus::Proven, ProofChecker::kCheckerId);
  ProofStatus status = ProofStatus::Unproven;
  ASSERT_TRUE(cache.lookup(valid, status));
  ASSERT_TRUE(!cache.lookup(bad_hash, status));

  // A cache with an unknown checker id is rejected even if its entry hash was
  // recomputed by hand.
  std::string serialized = cache.serialize();
  const std::string good_checker = "checker_id=nirqoba-proof-kernel-v1";
  const std::size_t pos = serialized.find(good_checker);
  ASSERT_TRUE(pos != std::string::npos);
  serialized.replace(pos, good_checker.size(), "checker_id=some-other-checker-v9");
  ProofCache rejected;
  std::string err;
  ASSERT_TRUE(!rejected.deserialize(serialized, err));

  // Oversized cache input fails closed before parsing.
  std::string huge(4 * 1024 * 1024 + 1, 'x');
  ASSERT_TRUE(!rejected.deserialize(huge, err));
}

TEST(NveProofCache, DeepDependencyGraphCycleDetectionIsIterative) {
  DependencyGraph graph;
  constexpr std::size_t kChainLength = 3000;
  for (std::size_t i = 0; i < kChainLength; ++i) {
    const std::string id = "node-" + std::to_string(i);
    std::vector<std::string> deps;
    if (i > 0) {
      deps.push_back("node-" + std::to_string(i - 1));
    }
    graph.upsert({id, sha256_hex(id), std::move(deps)});
  }
  std::vector<std::string> cycle;
  ASSERT_TRUE(!graph.has_cycle(cycle));

  graph.upsert({"node-0", sha256_hex("node-0"), {"node-" + std::to_string(kChainLength - 1)}});
  ASSERT_TRUE(graph.has_cycle(cycle));
  ASSERT_TRUE(cycle.size() >= 2);
  ASSERT_EQ(cycle.front(), std::string("node-0"));
}

TEST(NveProofCache, DependencyFingerprintChangeInvalidatesReuse) {
  DependencyGraph graph;
  graph.upsert({"base", sha256_hex("base-v1"), {}});
  graph.upsert({"derived", sha256_hex("derived-v1"), {"base"}});
  graph.upsert({"independent", sha256_hex("independent-v1"), {}});

  const std::string base_before = graph.dependency_fingerprint("base");
  const std::string derived_before = graph.dependency_fingerprint("derived");
  const std::string indep_before = graph.dependency_fingerprint("independent");
  ASSERT_TRUE(base_before != derived_before);

  ProofCache cache;
  const ProofCacheKey k_base{"base", sha256_hex("p-base"), sha256_hex("c-base"),
                             base_before};
  const ProofCacheKey k_derived{"derived", sha256_hex("p-derived"),
                                sha256_hex("c-derived"), derived_before};
  const ProofCacheKey k_indep{"independent", sha256_hex("p-independent"),
                              sha256_hex("c-independent"), indep_before};
  cache.store(k_base, ProofStatus::Proven, ProofChecker::kCheckerId);
  cache.store(k_derived, ProofStatus::Proven, ProofChecker::kCheckerId);
  cache.store(k_indep, ProofStatus::Proven, ProofChecker::kCheckerId);

  ProofStatus status = ProofStatus::Unproven;
  ASSERT_TRUE(cache.lookup(k_derived, status));
  ASSERT_TRUE(status == ProofStatus::Proven);

  // Change only the dependency artifact fingerprint.
  graph.upsert({"base", sha256_hex("base-v2"), {}});
  const std::string derived_after = graph.dependency_fingerprint("derived");
  ASSERT_TRUE(derived_after != derived_before);
  ASSERT_TRUE(graph.dependency_fingerprint("independent") == indep_before);

  // The affected proof's old key no longer matches the current dependency
  // fingerprint, so reuse is rejected until re-verification.
  const ProofCacheKey k_derived_new{"derived", sha256_hex("p-derived"),
                                     sha256_hex("c-derived"), derived_after};
  ASSERT_TRUE(!cache.lookup(k_derived_new, status));
  ASSERT_TRUE(cache.lookup(k_indep, status));

  // Selective invalidation removes the changed node and its dependents while
  // preserving the unaffected verified result.
  ASSERT_EQ(cache.invalidate_with_dependents(graph, "base"),
            static_cast<std::size_t>(2));
  ASSERT_TRUE(!cache.lookup(k_base, status));
  ASSERT_TRUE(!cache.lookup(k_derived, status));
  ASSERT_TRUE(cache.lookup(k_indep, status));
}

TEST(NveProofSerializer, S13CertificateAndBundleMutationFuzz) {
  Proposition prop = Proposition::make_binary(
      PropKind::Eq, Proposition::make_var("k"), Proposition::make_var("k"));
  ProofObligation ob = make_obligation("obl-s13", prop);
  ProofCertificate cert =
      make_cert(ob.obligation_id, {make_step(1, ProofRule::Refl, prop)}, 1);
  const std::string serialized = serialize_certificate(cert);
  ASSERT_TRUE(!serialized.empty());
  std::string err;
  ProofCertificate parsed;
  ASSERT_TRUE(deserialize_certificate(serialized, parsed, {}, err) ==
              ProofStatus::Proven);

  for (std::size_t pos = 0; pos < serialized.size(); pos += 3) {
    for (unsigned char mask : {0x01u, 0x80u}) {
      std::string mutated = serialized;
      mutated[pos] = static_cast<char>(
          static_cast<unsigned char>(mutated[pos]) ^ mask);
      ProofCertificate candidate;
      std::string parse_error;
      ASSERT_TRUE(deserialize_certificate(mutated, candidate, {},
                                          parse_error) != ProofStatus::Proven);
    }
  }
  for (std::size_t len = 0; len < serialized.size(); len += 2) {
    ProofCertificate candidate;
    std::string parse_error;
    ASSERT_TRUE(deserialize_certificate(serialized.substr(0, len), candidate,
                                        {}, parse_error) !=
                ProofStatus::Proven);
  }
  const std::string bundle = serialize_bundle(ob, cert);
  ProofObligation b_ob;
  ProofCertificate b_cert;
  ASSERT_TRUE(deserialize_bundle(bundle, b_ob, b_cert, {}, err) ==
              ProofStatus::Proven);
  for (std::size_t len = 0; len < bundle.size(); len += 3) {
    ProofObligation candidate_ob;
    ProofCertificate candidate_cert;
    std::string parse_error;
    ASSERT_TRUE(deserialize_bundle(bundle.substr(0, len), candidate_ob,
                                   candidate_cert, {}, parse_error) !=
                ProofStatus::Proven);
  }
}

TEST(NveProofSerializer, RejectsUnknownProofRuleAfterResign) {
  Proposition prop = Proposition::make_bool(true);
  ProofCertificate cert =
      make_cert("obl-unknown-rule", {make_step(1, ProofRule::TrueIntro, prop)}, 1);
  std::string serialized = serialize_certificate(cert);
  const std::string old_rule = "TrueIntro";
  const std::size_t rule_pos = serialized.find("step=1 " + old_rule + " ");
  ASSERT_TRUE(rule_pos != std::string::npos);
  serialized.replace(rule_pos + 7, old_rule.size(), "FakeRule!"); // same length
  const std::size_t footer_pos = serialized.rfind("integrity_sha256=");
  ASSERT_TRUE(footer_pos != std::string::npos);
  const std::string body = serialized.substr(0, footer_pos);
  serialized = body + "integrity_sha256=" + sha256_hex(body) + "\n";

  ProofCertificate parsed;
  std::string err;
  ASSERT_TRUE(deserialize_certificate(serialized, parsed, {}, err) ==
              ProofStatus::InvalidCertificate);
}


