#include "nirqoba/NVE/FfiTrustVerifier.h"

#include <array>
#include <chrono>
#include <fstream>
#include <sstream>
#include <unordered_set>

#include "nirqoba/Diagnostics/Diagnostic.h"

namespace nirq::nve {

namespace {

// Matches the parser's document limit so a metadata file cannot be read into
// memory in full only to be rejected afterwards.
constexpr std::size_t kMaxMetadataFileBytes = 4u * 1024u * 1024u;

std::string read_file_bytes(const std::string& path, bool& ok) {
  ok = false;
  std::ifstream in(path, std::ios::binary);
  if (!in.is_open()) return {};
  std::string content;
  std::array<char, 64u * 1024u> chunk{};
  while (in) {
    in.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
    const std::streamsize got = in.gcount();
    if (got <= 0) break;
    if (content.size() + static_cast<std::size_t>(got) >
        kMaxMetadataFileBytes) {
      return {};
    }
    content.append(chunk.data(), static_cast<std::size_t>(got));
  }
  if (in.bad()) return {};
  ok = true;
  return content;
}

}  // namespace

struct FfiTrustVerifier::Impl {
  DiagnosticEngine& diagnostics;
  std::unordered_map<std::string, const FunctionDecl*> symbol_declarations;
  std::unordered_map<const FunctionDecl*, std::string> declaration_symbols;
  NvePolicy nve_policy;
  ffi::TrustPolicy trust_policy;
  ffi::AbiTargetSpec target_spec = ffi::AbiTargetSpec::host_default();
  std::map<std::string, ffi::FfiContract> contracts;
  std::map<std::string, ffi::DependencyMetadata> dependency_metadata;
  std::vector<std::string> pending_registration_errors;

  std::size_t extern_decls = 0;
  std::size_t extern_calls = 0;
  std::size_t contracts_checked = 0;
  std::size_t advisories = 0;
  std::size_t trust_errs = 0;
  std::size_t abi_errs = 0;
  std::size_t meta_errs = 0;
  double elapsed_ms = 0.0;

  Impl(DiagnosticEngine& diag,
       std::unordered_map<std::string, const FunctionDecl*> sym_decls,
       std::unordered_map<const FunctionDecl*, std::string> decl_syms)
      : diagnostics(diag),
        symbol_declarations(std::move(sym_decls)),
        declaration_symbols(std::move(decl_syms)) {}

  bool is_strict() const {
    return trust_policy.mode == ffi::TrustPolicyMode::Strict ||
           nve_policy.mode == NvePolicyMode::Enforce;
  }

  void emit_ffi_advisory(const SourceLocation& loc, const std::string& boundary,
                         const std::string& detail,
                         const std::string& remediation) {
    ++advisories;
    diagnostics.security_warning(
        diag::kSecurityAdvisoryFfiBoundary, loc,
        "Security warning: NVE protection recommended: unverified FFI boundary '" +
            boundary + "': " + detail,
        remediation, "provide an explicit NVE-FFI-CONTRACT-V1 contract",
        diag::kSecurityLimitsDisclosure);
  }

  void emit_dep_advisory(const SourceLocation& loc, const std::string& dep_id,
                         const std::string& detail,
                         const std::string& remediation) {
    ++advisories;
    diagnostics.security_warning(
        diag::kSecurityAdvisoryDependencyTrust, loc,
        "Security warning: NVE protection recommended: dependency '" + dep_id +
            "': " + detail,
        remediation, "attach verified NVE-DEP-META-V1 metadata",
        diag::kSecurityLimitsDisclosure);
  }

  void emit_abi_error(const SourceLocation& loc, const std::string& msg,
                      const std::string& help) {
    ++abi_errs;
    diagnostics.error_with_fix(diag::kFfiContractViolation, loc, msg, help);
  }

  void emit_trust_error(const SourceLocation& loc, const std::string& msg,
                        const std::string& help) {
    ++trust_errs;
    diagnostics.error_with_fix(diag::kTrustBoundaryViolation, loc, msg, help);
  }

  void emit_meta_error(const SourceLocation& loc, const std::string& msg,
                       const std::string& help) {
    ++meta_errs;
    diagnostics.error_with_fix(diag::kDependencyMetadataViolation, loc, msg,
                               help);
  }

  void load_configured_metadata_files() {
    for (const auto& path : trust_policy.metadata_paths) {
      bool ok = false;
      const std::string content = read_file_bytes(path, ok);
      if (!ok) {
        emit_meta_error(SourceLocation{},
                        "cannot read FFI/dependency metadata file '" + path +
                            "' (missing, unreadable, or larger than 4 MiB)",
                        "check --nve-ffi-metadata or [nve.trust].metadata path");
        continue;
      }
      if (content.rfind("format_version=NVE-FFI-CONTRACT-V1\n", 0) == 0) {
        ffi::FfiContract c;
        std::string err;
        if (!ffi::parse_ffi_contract(content, c, err)) {
          emit_meta_error(SourceLocation{},
                          "malformed FFI contract '" + path + "': " + err,
                          "regenerate canonical NVE-FFI-CONTRACT-V1 metadata");
          continue;
        }
        // A later metadata file must not silently override a contract that an
        // earlier file (for example a command-line one) already defined.
        // Duplicate definitions are ambiguous authority and fail closed.
        if (contracts.find(c.symbol) != contracts.end()) {
          emit_meta_error(
              SourceLocation{},
              "duplicate FFI contract for symbol '" + c.symbol + "' in '" +
                  path + "'",
              "declare each symbol in exactly one NVE-FFI-CONTRACT-V1 file");
          continue;
        }
        contracts[c.symbol] = std::move(c);
      } else if (content.rfind("format_version=NVE-DEP-META-V1\n", 0) == 0) {
        ffi::DependencyMetadata m;
        std::string err;
        if (!ffi::parse_dependency_metadata(content, m, err)) {
          emit_meta_error(SourceLocation{},
                          "malformed dependency metadata '" + path + "': " +
                              err,
                          "regenerate canonical NVE-DEP-META-V1 metadata");
          continue;
        }
        if (dependency_metadata.find(m.dependency_id) !=
            dependency_metadata.end()) {
          emit_meta_error(
              SourceLocation{},
              "duplicate dependency metadata for '" + m.dependency_id +
                  "' in '" + path + "'",
              "declare each dependency in exactly one NVE-DEP-META-V1 file");
          continue;
        }
        dependency_metadata[m.dependency_id] = std::move(m);
      } else {
        emit_meta_error(SourceLocation{},
                        "unrecognized metadata format in '" + path + "'",
                        "expected NVE-FFI-CONTRACT-V1 or NVE-DEP-META-V1");
      }
    }
  }

  ffi::TrustLevel effective_symbol_trust(
      const std::string& sym, const ffi::FfiContract* contract,
      const SourceLocation& loc) {
    const ffi::TrustLevel sym_override = trust_policy.resolve_symbol(sym);
    const ffi::TrustLevel dep_override =
        (contract && !contract->dependency_name.empty())
            ? trust_policy.resolve_dependency(contract->dependency_name)
            : ffi::TrustLevel::Unspecified;

    ffi::TrustLevel requested = ffi::TrustLevel::Unspecified;
    if (sym_override != ffi::TrustLevel::Unspecified) {
      requested = sym_override;
    } else if (dep_override != ffi::TrustLevel::Unspecified) {
      requested = dep_override;
    } else if (contract &&
               contract->declared_trust_level != ffi::TrustLevel::Unspecified) {
      requested = contract->declared_trust_level;
    }

    if (requested == ffi::TrustLevel::Prohibited) {
      emit_trust_error(
          loc,
          "external boundary '" + sym + "' is prohibited by trust policy",
          "remove the dependency/call or update the explicit trust policy");
      return ffi::TrustLevel::Prohibited;
    }

    // Never silently promote: a contract's own declaration is NOT proof of
    // IndependentlyVerified. Require kernel-verified dependency evidence.
    if (requested == ffi::TrustLevel::IndependentlyVerified) {
      bool verified = false;
      if (contract && !contract->dependency_name.empty()) {
        auto it = dependency_metadata.find(contract->dependency_name);
        if (it != dependency_metadata.end() &&
            it->second.has_independent_evidence()) {
          verified = true;
        }
      }
      if (!verified) {
        emit_trust_error(
            loc,
            "external boundary '" + sym +
                "' claims independently_verified without kernel-verified "
                "proof/TV evidence",
            "supply verified NVE-DEP-META-V1 evidence or downgrade trust level "
            "explicitly");
        return ffi::TrustLevel::ExplicitlyTrusted;
      }
      return ffi::TrustLevel::IndependentlyVerified;
    }

    if (requested == ffi::TrustLevel::ContractVerified) {
      if (!contract || !contract->is_complete()) {
        emit_trust_error(
            loc,
            "external boundary '" + sym +
                "' requires contract_verified but lacks a complete explicit "
                "NVE-FFI-CONTRACT-V1 contract",
            "supply a complete contract specifying ABI, layout, ownership, "
            "aliasing, lifetime, release, and effects");
        return ffi::TrustLevel::ExplicitlyTrusted;
      }
      return ffi::TrustLevel::ContractVerified;
    }

    if (requested == ffi::TrustLevel::RuntimeEnforced) {
      return ffi::TrustLevel::RuntimeEnforced;
    }

    if (requested == ffi::TrustLevel::ExplicitlyTrusted) {
      return ffi::TrustLevel::ExplicitlyTrusted;
    }

    return ffi::TrustLevel::Unspecified;
  }

  void check_extern_decl(const FunctionDecl& decl) {
    ++extern_decls;
    const std::string& sym = decl.name();
    auto it = contracts.find(sym);
    const ffi::FfiContract* contract = it != contracts.end() ? &it->second : nullptr;

    if (contract != nullptr) {
      ++contracts_checked;
      const auto validation = ffi::validate_ffi_contract(
          *contract, target_spec, decl.parameters().size(),
          decl.is_variadic(), decl.calling_convention());
      if (!validation.ok) {
        for (const auto& issue : validation.issues) {
          emit_abi_error(
              decl.location(),
              "FFI contract violation on '" + sym + "' (" +
                  ffi::contract_issue_kind_name(issue.kind) + "): " +
                  issue.message,
              issue.remediation);
        }
      }
    }

    const ffi::TrustLevel level =
        effective_symbol_trust(sym, contract, decl.location());
    if (level == ffi::TrustLevel::Prohibited) return;

    const bool strict = is_strict();
    if (level == ffi::TrustLevel::Unspecified) {
      if (strict &&
          ffi::trust_level_rank(ffi::TrustLevel::ExplicitlyTrusted) <=
              ffi::trust_level_rank(trust_policy.min_level)) {
        emit_trust_error(
            decl.location(),
            "external function '" + sym +
                "' has no explicit trust classification or contract under "
                "strict trust policy",
            "attach an explicit NVE-FFI-CONTRACT-V1 contract or set "
            "[nve.trust] / --nve-trust-min");
      } else if (strict) {
        emit_trust_error(
            decl.location(),
            "external function '" + sym +
                "' is untrusted under strict trust policy",
            "classify '" + sym + "' with verified evidence or downgrade policy");
      } else if (contract == nullptr) {
        emit_ffi_advisory(
            decl.location(), sym,
            "missing explicit external contract; all arguments, returns, "
            "pointers, and effects are treated conservatively as untrusted",
            "add a versioned NVE-FFI-CONTRACT-V1 contract describing ABI, "
            "ownership, lifetime, and effects");
      }
    } else if (level == ffi::TrustLevel::ExplicitlyTrusted) {
      if (strict &&
          ffi::trust_level_rank(level) <
              ffi::trust_level_rank(trust_policy.min_level)) {
        emit_trust_error(
            decl.location(),
            "external function '" + sym +
                "' is explicitly_trusted, below strict minimum '" +
                std::string(ffi::trust_level_name(trust_policy.min_level)) +
                "'",
            "provide contract or independent verification evidence");
      } else {
        emit_ffi_advisory(
            decl.location(), sym,
            "explicitly trusted by project policy (not verified); external "
            "implementation remains outside NVE's proof boundary",
            "upgrade to contract_verified or independently_verified when "
            "evidence is available");
      }
    }
  }

  void check_external_call(const CallExpr& call) {
    if (!call.is_external_call()) return;
    ++extern_calls;
    std::string sym = call.callee();
    if (sym.empty() && call.callee_expr() &&
        call.callee_expr()->kind() == Expr::Kind::Name) {
      sym = static_cast<const NameExpr&>(*call.callee_expr()).name();
    }
    if (sym.empty()) return;
    auto it = contracts.find(sym);
    if (it == contracts.end()) return;
    const auto abi_check = ffi::validate_abi_compatibility(
        it->second, target_spec, call.arguments().size(),
        call.is_external_variadic(), call.external_calling_convention());
    if (!abi_check.ok) {
      for (const auto& issue : abi_check.issues) {
        emit_abi_error(
            call.location(),
            "FFI call ABI mismatch for '" + sym + "' (" +
                ffi::contract_issue_kind_name(issue.kind) + "): " +
                issue.message,
            issue.remediation);
      }
    }
  }

  void scan_call(const CallExpr& call) {
    check_external_call(call);
    scan_expr(call.callee_expr());
    scan_expr(call.receiver());
    for (const auto& arg : call.arguments()) scan_expr(arg.get());
    for (const auto& value_arg : call.value_arguments()) {
      scan_expr(value_arg.get());
    }
  }

  void scan_pattern(const Pattern& pattern) {
    scan_expr(pattern.literal_expr.get());
    if (pattern.subpattern) scan_pattern(*pattern.subpattern);
    for (const auto& element : pattern.elements) {
      if (element) scan_pattern(*element);
    }
    for (const auto& field : pattern.fields) {
      if (field.pattern) scan_pattern(*field.pattern);
    }
    if (pattern.range_lower) scan_pattern(*pattern.range_lower);
    if (pattern.range_upper) scan_pattern(*pattern.range_upper);
  }

  void scan_expr(const Expr* expr) {
    if (!expr) return;
    switch (expr->kind()) {
      case Expr::Kind::Call:
        scan_call(static_cast<const CallExpr&>(*expr));
        return;
      case Expr::Kind::ArrayLiteral: {
        const auto& arr = static_cast<const ArrayLiteralExpr&>(*expr);
        for (const auto& element : arr.elements()) scan_expr(element.get());
        return;
      }
      case Expr::Kind::TupleLiteral: {
        const auto& tuple = static_cast<const TupleLiteralExpr&>(*expr);
        for (const auto& element : tuple.elements()) scan_expr(element.get());
        return;
      }
      case Expr::Kind::StructInit: {
        const auto& init = static_cast<const StructInitExpr&>(*expr);
        for (const auto& field : init.field_inits()) {
          scan_expr(field.second.get());
        }
        for (const auto& positional : init.positional_inits()) {
          scan_expr(positional.get());
        }
        return;
      }
      case Expr::Kind::Unary:
        scan_expr(&static_cast<const UnaryExpr&>(*expr).operand());
        return;
      case Expr::Kind::Binary: {
        const auto& bin = static_cast<const BinaryExpr&>(*expr);
        scan_expr(&bin.lhs());
        scan_expr(&bin.rhs());
        return;
      }
      case Expr::Kind::Cast:
        scan_expr(&static_cast<const CastExpr&>(*expr).operand());
        return;
      case Expr::Kind::Conditional: {
        const auto& c = static_cast<const ConditionalExpr&>(*expr);
        scan_expr(&c.condition());
        scan_expr(&c.then_value());
        scan_expr(&c.else_value());
        return;
      }
      case Expr::Kind::MemberAccess:
        scan_expr(&static_cast<const MemberAccessExpr&>(*expr).base());
        return;
      case Expr::Kind::Index: {
        const auto& ix = static_cast<const IndexExpr&>(*expr);
        scan_expr(&ix.base());
        scan_expr(&ix.index());
        return;
      }
      case Expr::Kind::Await:
        scan_expr(&static_cast<const AwaitExpr&>(*expr).operand());
        return;
      case Expr::Kind::Propagate:
        scan_expr(&static_cast<const PropagateExpr&>(*expr).operand());
        return;
      case Expr::Kind::Readonly:
        scan_expr(&static_cast<const ReadonlyExpr&>(*expr).operand());
        return;
      case Expr::Kind::Old:
        scan_expr(&static_cast<const OldExpr&>(*expr).operand());
        return;
      case Expr::Kind::Launch:
        scan_call(static_cast<const LaunchExpr&>(*expr).call());
        return;
      case Expr::Kind::Closure:
        scan_block(static_cast<const ClosureExpr&>(*expr).body());
        return;
      case Expr::Kind::Is: {
        const auto& test = static_cast<const IsExpr&>(*expr);
        scan_expr(&test.subject());
        if (test.pattern()) scan_pattern(*test.pattern());
        return;
      }
      case Expr::Kind::Match: {
        const auto& match = static_cast<const MatchExpr&>(*expr);
        scan_expr(&match.subject());
        for (const auto& arm : match.arms()) {
          if (arm.pattern) scan_pattern(*arm.pattern);
          scan_expr(arm.label.get());
          scan_expr(arm.guard.get());
          scan_expr(arm.body.get());
        }
        return;
      }
      case Expr::Kind::Attempt: {
        const auto& attempt = static_cast<const AttemptExpr&>(*expr);
        if (attempt.form() == AttemptForm::Grouped) {
          scan_block(attempt.body());
        } else {
          scan_expr(&attempt.subject());
        }
        for (const auto& arm : attempt.arms()) scan_stmt(arm.body.get());
        return;
      }
      case Expr::Kind::IntegerLiteral:
      case Expr::Kind::FloatLiteral:
      case Expr::Kind::CharLiteral:
      case Expr::Kind::StringLiteral:
      case Expr::Kind::BoolLiteral:
      case Expr::Kind::Name:
      case Expr::Kind::Result:
        return;
    }
  }

  void scan_block(const BlockStmt& block) {
    for (const auto& s : block.statements()) scan_stmt(s.get());
  }

  void scan_stmt(const Stmt* stmt) {
    if (!stmt) return;
    switch (stmt->kind()) {
      case Stmt::Kind::Block:
        scan_block(static_cast<const BlockStmt&>(*stmt));
        return;
      case Stmt::Kind::Expression:
        scan_expr(&static_cast<const ExprStmt&>(*stmt).expr());
        return;
      case Stmt::Kind::Return:
        scan_expr(static_cast<const ReturnStmt&>(*stmt).value());
        return;
      case Stmt::Kind::VariableDeclaration:
        scan_expr(
            &static_cast<const VariableDeclarationStmt&>(*stmt).initializer());
        return;
      case Stmt::Kind::Assignment: {
        const auto& a = static_cast<const AssignmentStmt&>(*stmt);
        scan_expr(&a.target());
        scan_expr(&a.value());
        return;
      }
      case Stmt::Kind::CompoundAssignment: {
        const auto& a = static_cast<const CompoundAssignmentStmt&>(*stmt);
        scan_expr(&a.target());
        scan_expr(&a.value());
        return;
      }
      case Stmt::Kind::Destructuring: {
        const auto& d = static_cast<const DestructuringStmt&>(*stmt);
        if (d.pattern_ptr()) scan_pattern(*d.pattern_ptr());
        scan_expr(&d.value());
        return;
      }
      case Stmt::Kind::If: {
        const auto& i = static_cast<const IfStmt&>(*stmt);
        scan_expr(&i.condition());
        scan_block(i.then_branch());
        scan_stmt(i.else_branch());
        return;
      }
      case Stmt::Kind::While: {
        const auto& w = static_cast<const WhileStmt&>(*stmt);
        scan_expr(&w.condition());
        scan_block(w.body());
        return;
      }
      case Stmt::Kind::For: {
        const auto& f = static_cast<const ForStmt&>(*stmt);
        scan_stmt(f.initializer());
        scan_expr(f.condition());
        scan_stmt(f.step());
        scan_block(f.body());
        return;
      }
      case Stmt::Kind::ForIn: {
        const auto& f = static_cast<const ForInStmt&>(*stmt);
        scan_expr(&f.container());
        scan_block(f.body());
        return;
      }
      case Stmt::Kind::DoWhile: {
        const auto& d = static_cast<const DoWhileStmt&>(*stmt);
        scan_block(d.body());
        scan_expr(&d.condition());
        return;
      }
      case Stmt::Kind::Switch: {
        const auto& sw = static_cast<const SwitchStmt&>(*stmt);
        scan_expr(&sw.subject());
        for (const auto& arm : sw.cases()) {
          if (arm.pattern) scan_pattern(*arm.pattern);
          scan_expr(arm.label.get());
          scan_expr(arm.guard.get());
          if (arm.body) scan_block(*arm.body);
        }
        return;
      }
      case Stmt::Kind::Match: {
        const auto& m = static_cast<const MatchStmt&>(*stmt);
        scan_expr(&m.subject());
        for (const auto& arm : m.arms()) {
          if (arm.pattern) scan_pattern(*arm.pattern);
          scan_expr(arm.guard.get());
          if (arm.body) scan_block(*arm.body);
        }
        return;
      }
      case Stmt::Kind::Label:
        scan_stmt(static_cast<const LabelStmt&>(*stmt).body());
        return;
      case Stmt::Kind::Timeout: {
        const auto& t = static_cast<const TimeoutStmt&>(*stmt);
        scan_expr(&t.duration());
        scan_block(t.body());
        return;
      }
      case Stmt::Kind::TaskScope:
        scan_block(static_cast<const TaskScopeStmt&>(*stmt).body());
        return;
      case Stmt::Kind::StreamFor:
        scan_block(static_cast<const StreamForStmt&>(*stmt).body());
        return;
      case Stmt::Kind::Verify: {
        const auto& v = static_cast<const VerifyStmt&>(*stmt);
        for (const auto& clause : v.clauses()) scan_expr(clause.condition.get());
        return;
      }
      case Stmt::Kind::DeferredCleanup:
        scan_expr(&static_cast<const DeferredCleanupStmt&>(*stmt).expression());
        return;
      case Stmt::Kind::Fallback:
        scan_expr(&static_cast<const FallbackStmt&>(*stmt).value());
        return;
      case Stmt::Kind::Resolve:
        scan_expr(&static_cast<const ResolveStmt&>(*stmt).value());
        return;
      case Stmt::Kind::Break:
      case Stmt::Kind::Continue:
      case Stmt::Kind::Goto:
      case Stmt::Kind::Seal:
        return;
    }
  }

  void verify_registered_dependencies() {
    for (const auto& [dep_id, meta] : dependency_metadata) {
      const auto res = ffi::verify_dependency_metadata(
          meta, target_spec, dep_id, meta.version, meta.content_sha256,
          meta.content_size, trust_policy);
      if (!res.valid) {
        for (const auto& reason : res.reasons) {
          if (res.status == ffi::DependencyStatus::Prohibited ||
              res.status == ffi::DependencyStatus::InsufficientEvidence ||
              res.status == ffi::DependencyStatus::EscalationAttempt) {
            emit_trust_error(SourceLocation{}, reason,
                             "update dependency trust policy or supply "
                             "required verified evidence");
          } else {
            emit_meta_error(SourceLocation{}, reason,
                            "regenerate valid NVE-DEP-META-V1 metadata");
          }
        }
      } else if (res.effective_trust_level ==
                 ffi::TrustLevel::ExplicitlyTrusted) {
        emit_dep_advisory(
            SourceLocation{}, dep_id,
            "explicitly trusted by project policy (not verified); checksum, "
            "signature, or registry claim does not prove correctness",
            "supply contract or independent proof/TV evidence");
      }
    }
  }

  std::size_t run_all(std::vector<Program*> programs) {
    const auto start = std::chrono::steady_clock::now();
    const std::size_t errors_before = trust_errs + abi_errs + meta_errs;

    for (const std::string& message : pending_registration_errors) {
      emit_meta_error(SourceLocation{}, message,
                      "declare each symbol or dependency in exactly one metadata record");
    }
    pending_registration_errors.clear();
    load_configured_metadata_files();
    verify_registered_dependencies();

    std::unordered_set<const FunctionDecl*> visited;
    for (Program* program : programs) {
      if (!program) continue;
      for (const auto& fn : program->functions()) {
        if (!fn || !visited.insert(fn.get()).second) continue;
        if (fn->is_external()) {
          check_extern_decl(*fn);
        } else {
          scan_block(fn->body());
        }
      }
    }

    const auto end = std::chrono::steady_clock::now();
    elapsed_ms =
        std::chrono::duration<double, std::milli>(end - start).count();
    return (trust_errs + abi_errs + meta_errs) - errors_before;
  }
};

FfiTrustVerifier::FfiTrustVerifier(
    DiagnosticEngine& diagnostics,
    std::unordered_map<std::string, const FunctionDecl*> symbol_declarations,
    std::unordered_map<const FunctionDecl*, std::string> declaration_symbols)
    : impl_(std::make_unique<Impl>(diagnostics, std::move(symbol_declarations),
                                   std::move(declaration_symbols))) {}

FfiTrustVerifier::~FfiTrustVerifier() = default;

void FfiTrustVerifier::set_policy(NvePolicy policy) {
  impl_->nve_policy = policy;
}

void FfiTrustVerifier::set_trust_policy(ffi::TrustPolicy policy) {
  impl_->trust_policy = std::move(policy);
}

void FfiTrustVerifier::set_target_spec(ffi::AbiTargetSpec target) {
  impl_->target_spec = std::move(target);
}

void FfiTrustVerifier::register_contract(ffi::FfiContract contract) {
  const std::string key = contract.symbol;
  if (impl_->contracts.find(key) != impl_->contracts.end()) {
    impl_->pending_registration_errors.push_back(
        "duplicate FFI contract for symbol '" + key + "'");
    return;
  }
  impl_->contracts.emplace(key, std::move(contract));
}

void FfiTrustVerifier::register_dependency_metadata(
    ffi::DependencyMetadata metadata) {
  const std::string key = metadata.dependency_id;
  if (impl_->dependency_metadata.find(key) !=
      impl_->dependency_metadata.end()) {
    impl_->pending_registration_errors.push_back(
        "duplicate dependency metadata for '" + key + "'");
    return;
  }
  impl_->dependency_metadata.emplace(key, std::move(metadata));
}

std::size_t FfiTrustVerifier::run(std::vector<Program*> programs) {
  return impl_->run_all(std::move(programs));
}

std::size_t FfiTrustVerifier::extern_declarations_seen() const {
  return impl_->extern_decls;
}
std::size_t FfiTrustVerifier::extern_calls_checked() const {
  return impl_->extern_calls;
}
std::size_t FfiTrustVerifier::contracts_validated() const {
  return impl_->contracts_checked;
}
std::size_t FfiTrustVerifier::boundary_advisories() const {
  return impl_->advisories;
}
std::size_t FfiTrustVerifier::trust_errors() const { return impl_->trust_errs; }
std::size_t FfiTrustVerifier::abi_errors() const { return impl_->abi_errs; }
std::size_t FfiTrustVerifier::metadata_errors() const {
  return impl_->meta_errs;
}
double FfiTrustVerifier::elapsed_milliseconds() const {
  return impl_->elapsed_ms;
}

}  // namespace nirq::nve
