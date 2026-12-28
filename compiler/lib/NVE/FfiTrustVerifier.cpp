#include "nirqoba/NVE/FfiTrustVerifier.h"

#include <chrono>
#include <fstream>
#include <sstream>
#include <unordered_set>

#include "nirqoba/Diagnostics/Diagnostic.h"

namespace nirq::nve {

namespace {

std::string read_file_bytes(const std::string& path, bool& ok) {
  std::ifstream in(path, std::ios::binary);
  if (!in.is_open()) {
    ok = false;
    return {};
  }
  std::ostringstream ss;
  ss << in.rdbuf();
  ok = true;
  return ss.str();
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
                            "'",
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

  void scan_expr(const Expr* expr) {
    if (!expr) return;
    switch (expr->kind()) {
      case Expr::Kind::Call: {
        const auto& call = static_cast<const CallExpr&>(*expr);
        if (call.is_external_call()) {
          ++extern_calls;
          std::string sym = call.callee();
          if (sym.empty() && call.callee_expr() &&
              call.callee_expr()->kind() == Expr::Kind::Name) {
            sym = static_cast<const NameExpr&>(*call.callee_expr()).name();
          }
          if (!sym.empty()) {
            auto it = contracts.find(sym);
            const ffi::FfiContract* contract =
                it != contracts.end() ? &it->second : nullptr;
            if (contract != nullptr) {
              const auto abi_check = ffi::validate_abi_compatibility(
                  *contract, target_spec, call.arguments().size(),
                  call.is_external_variadic(),
                  call.external_calling_convention());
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
          }
        }
        scan_expr(call.callee_expr());
        scan_expr(call.receiver());
        for (const auto& arg : call.arguments()) scan_expr(arg.get());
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
      case Expr::Kind::Closure:
        scan_block(static_cast<const ClosureExpr&>(*expr).body());
        return;
      default:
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
      case Stmt::Kind::VariableDeclaration: {
        const auto& v = static_cast<const VariableDeclarationStmt&>(*stmt);
        if (v.has_initializer()) scan_expr(&v.initializer());
        return;
      }
      case Stmt::Kind::Assignment: {
        const auto& a = static_cast<const AssignmentStmt&>(*stmt);
        scan_expr(&a.target());
        scan_expr(&a.value());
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
      default:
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
  impl_->contracts[key] = std::move(contract);
}

void FfiTrustVerifier::register_dependency_metadata(
    ffi::DependencyMetadata metadata) {
  const std::string key = metadata.dependency_id;
  impl_->dependency_metadata[key] = std::move(metadata);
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
