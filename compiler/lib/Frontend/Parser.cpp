#include "nirqoba/Frontend/Parser.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace nirq {
using namespace std;
namespace {

constexpr const char* kUnknownType = "NRQ2003";
// `soa<T>` is parsed and typed, but nothing may use it until the allocation and
// tracing stages land: a container that allocates without a strided trace
// callback would let a reference column be collected while still reachable, which
// is a use-after-free rather than a missing feature. Gated until stage 3.
constexpr const char* kSoaNotReady = "NRQ5010";

bool is_type_keyword(TokenKind kind) {
  switch (kind) {
    case TokenKind::KwInt:
    case TokenKind::KwI8:
    case TokenKind::KwI16:
    case TokenKind::KwI32:
    case TokenKind::KwI64:
    case TokenKind::KwU8:
    case TokenKind::KwU16:
    case TokenKind::KwU32:
    case TokenKind::KwU64:
    case TokenKind::KwByte:
    case TokenKind::KwChar:
    case TokenKind::KwF32:
    case TokenKind::KwF64:
    case TokenKind::KwInt8:
    case TokenKind::KwInt16:
    case TokenKind::KwInt32:
    case TokenKind::KwInt64:
    case TokenKind::KwUInt:
    case TokenKind::KwUInt8:
    case TokenKind::KwUInt16:
    case TokenKind::KwUInt32:
    case TokenKind::KwUInt64:
    case TokenKind::KwIsize:
    case TokenKind::KwUsize:
    case TokenKind::KwInt4:
    case TokenKind::KwUInt4:
    case TokenKind::KwInt12:
    case TokenKind::KwUInt12:
    case TokenKind::KwInt24:
    case TokenKind::KwUInt24:
    case TokenKind::KwTernary:
    case TokenKind::KwFloat:
    case TokenKind::KwDouble:
    case TokenKind::KwFloat16:
    case TokenKind::KwFloat4:
    case TokenKind::KwFloat8:
    case TokenKind::KwFloat12:
    case TokenKind::KwFloat24:
    case TokenKind::KwUFloat4:
    case TokenKind::KwUFloat8:
    case TokenKind::KwUFloat12:
    case TokenKind::KwUFloat16:
    case TokenKind::KwUFloat24:
    case TokenKind::KwString:
    case TokenKind::KwStringOwned:
    case TokenKind::KwBool:
    case TokenKind::KwVoid:
      return true;
    default:
      return false;
  }
}

// A token that can begin the operand after a binary operator. Used by the cast
// type parser to tell a pointer suffix from multiplication: `x as int * 2`
// multiplies, while `x as Node*` names a pointer because nothing follows the
// star that could be an operand.
bool starts_expression_operand(TokenKind kind) {
  switch (kind) {
    case TokenKind::IntegerLiteral:
    case TokenKind::FloatLiteral:
    case TokenKind::CharLiteral:
    case TokenKind::StringLiteral:
    case TokenKind::Identifier:
    case TokenKind::LParen:
    case TokenKind::LBracket:
    case TokenKind::Plus:
    case TokenKind::Minus:
    case TokenKind::Bang:
    case TokenKind::Tilde:
    case TokenKind::Amp:
    case TokenKind::Star:
    case TokenKind::StarStar:
    case TokenKind::PlusPlus:
    case TokenKind::MinusMinus:
    case TokenKind::KwAwait:
    case TokenKind::KwPropagate:
    case TokenKind::KwFn:
    case TokenKind::KwMatch:
    case TokenKind::KwTrue:
    case TokenKind::KwFalse:
    case TokenKind::KwPrint:
      return true;
    default:
      return false;
  }
}

}  // namespace

string_view phase_for_keyword(TokenKind kind) {
  switch (kind) {
    case TokenKind::KwFn:
      // `fn` introduces a closure expression, so it is only valid where a value
      // is expected. Naming the phase keeps the message accurate at a position
      // that is not an expression.
      return "Phase 15 (closures)";
    case TokenKind::KwModule:
    case TokenKind::KwImport:
    case TokenKind::KwPublic:
    case TokenKind::KwPrivate:
    case TokenKind::KwProtected:
      return "Phase 5";
    default:
      return "a later phase";
  }
}

Parser::Parser(vector<Token> tokens, DiagnosticEngine& diagnostics,
               TargetPlatform platform, std::string source_text)
    : tokens_(move(tokens)),
      source_text_(move(source_text)),
      diagnostics_(diagnostics),
      target_platform_(move(platform)) {}

const Token& Parser::peek(size_t lookahead) const {
  const size_t index = position_ + lookahead;
  if (index >= tokens_.size()) return tokens_.back();
  return tokens_[index];
}

const Token& Parser::previous() const {
  return position_ == 0 ? tokens_.front() : tokens_[position_ - 1];
}

Parser::SpeculativeCheckpoint Parser::begin_speculative_parse() {
  SpeculativeCheckpoint checkpoint;
  checkpoint.position = position_;
  checkpoint.delimiter_depth = delimiter_depth_;
  checkpoint.parse_depth_reported = parse_depth_reported_;
  checkpoint.pending_diagnostic_count = pending_diagnostics_.size();
  checkpoint.pending_token_split_count = pending_token_splits_.size();
  ++speculative_depth_;
  return checkpoint;
}

void Parser::commit_speculative_parse() {
  --speculative_depth_;
  if (speculative_depth_ != 0) return;
  for (Diagnostic& diagnostic : pending_diagnostics_) {
    diagnostics_.report(Severity::Error, move(diagnostic.code),
                        diagnostic.location, move(diagnostic.message),
                        move(diagnostic.help), move(diagnostic.suggestion));
  }
  pending_diagnostics_.clear();
  pending_token_splits_.clear();
}

void Parser::restore_speculative_parse(const SpeculativeCheckpoint& checkpoint) {
  --speculative_depth_;
  while (pending_token_splits_.size() > checkpoint.pending_token_split_count) {
    PendingTokenSplit& split = pending_token_splits_.back();
    tokens_[split.index] = move(split.token);
    pending_token_splits_.pop_back();
  }
  pending_diagnostics_.resize(checkpoint.pending_diagnostic_count);
  position_ = checkpoint.position;
  delimiter_depth_ = checkpoint.delimiter_depth;
  parse_depth_reported_ = checkpoint.parse_depth_reported;
}

bool Parser::check(TokenKind kind) const { return peek().kind == kind; }

void Parser::report_parse_depth_limit() {
  // Report once: the unwinding path can cross the bound again at several
  // levels, and repeating the same diagnosis buries the source location.
  if (parse_depth_reported_) return;
  parse_depth_reported_ = true;
  error_at(peek(), diag::kParseNestingLimit,
           "source nesting is deeper than the parser supports (" +
               to_string(kMaxParseDepth) + " levels)");
}

void Parser::account_consumed_token(TokenKind kind) {
  switch (kind) {
    case TokenKind::LParen:
    case TokenKind::LBracket:
    case TokenKind::LBrace:
      ++delimiter_depth_;
      break;
    case TokenKind::RParen:
    case TokenKind::RBracket:
    case TokenKind::RBrace:
      if (delimiter_depth_ > 0) --delimiter_depth_;
      break;
    default:
      break;
  }
}

bool Parser::match(TokenKind kind) {
  if (!check(kind)) return false;
  account_consumed_token(tokens_[position_].kind);
  ++position_;
  return true;
}

Token Parser::advance() {
  const Token token = peek();
  if (position_ + 1 < tokens_.size()) {
    account_consumed_token(token.kind);
    ++position_;
  }
  return token;
}

const Token& Parser::expect(TokenKind kind, string_view context) {
  // A type nested in another generic can close with the lexer's single `>>`
  // token, as in `owned_array<managed<T>>`. Type contexts are the only callers
  // that expect a bare '>', so split the token here and leave the second half
  // for the enclosing type. Shift expressions still use GreaterGreater as one
  // operator because they never go through expect().
  if (kind == TokenKind::Greater && check(TokenKind::GreaterGreater)) {
    // Split the lexer's single `>>` in place rather than inserting a token:
    // insertion can reallocate tokens_ and invalidate the live `const Token&`
    // references parse_function() holds. The slot keeps representing the
    // second '>', which is still unconsumed, so position_ does not move.
    if (speculative_depth_ > 0)
      pending_token_splits_.push_back(
          PendingTokenSplit{position_, tokens_[position_]});
    split_greater_ = tokens_[position_];
    split_greater_.kind = TokenKind::Greater;
    split_greater_.text = ">";
    split_greater_.location.length = 1;
    Token& second = tokens_[position_];
    second.kind = TokenKind::Greater;
    second.text = ">";
    second.location.offset += 1;
    second.location.column += 1;
    second.location.length = 1;
    return split_greater_;
  }
  if (check(kind)) {
    account_consumed_token(tokens_[position_].kind);
    return tokens_[position_++];
  }
  error_at(peek(), diag::kExpectedToken,
           "expected '" + string(token_kind_name(kind)) + "' " + string(context) +
               ", found " + describe_token(peek()));
  return peek();
}

void Parser::error_at(const Token& token, string_view code, string message) {
  if (speculative_depth_ > 0) {
    pending_diagnostics_.push_back(Diagnostic{Severity::Error, string(code),
                                              token.location, string(message),
                                              {}, {}});
    return;
  }
  diagnostics_.error(string(code), token.location, move(message));
}

void Parser::report_phase_gap(const Token& token, string_view feature,
                             string_view phase) {
  diagnostics_.error(diag::kNotImplementedInPhase1, token.location,
                     "'" + string(feature) + "' is specified for " + string(phase) +
                         " and is not available in Phase 4");
}

void Parser::synchronize() {
  while (!check(TokenKind::EndOfFile)) {
    if (previous().kind == TokenKind::Semicolon) return;
    switch (peek().kind) {
      case TokenKind::Semicolon:
        advance();
        return;
      case TokenKind::RBrace:
        return;
      case TokenKind::KwFunction:
      case TokenKind::KwStruct:
      case TokenKind::KwLet:
      case TokenKind::KwVar:
      case TokenKind::KwConst:
      case TokenKind::KwIf:
      case TokenKind::KwWhile:
      case TokenKind::KwFor:
      case TokenKind::KwBreak:
      case TokenKind::KwContinue:
      case TokenKind::KwReturn:
        return;
      default:
        advance();
        break;
    }
  }
}

namespace {
// A method is a function whose first parameter is the instance it acts on. Moving
// it out of the class body here means Sema, lowering and the ABI see one ordinary
// function called `Class_method`, which is the symbol it is emitted under.
void desugar_class_methods(ClassDecl& decl, Program& program) {
  // A generic class is a template: its methods are written against its type
  // variables, so they stay in the declaration and each instance clones them.
  if (decl.is_generic()) return;
  const Type self_type = Type::pointer_type(Type::struct_type(decl.name()));
  for (std::unique_ptr<FunctionDecl>& method : decl.take_methods()) {
    if (!method) continue;
    const std::string method_name = method->name();
    method->set_name(decl.name() + "_" + method_name);
    // A static method acts on the class, so it has no instance to receive and
    // the call has no implicit first argument.
    if (!method->is_static()) {
      Parameter self;
      self.name = "self";
      self.type = self_type;
      self.location = method->location();
      // The instance belongs to the caller, so the method borrows it rather than
      // owning a copy: the borrow is what keeps the method from releasing storage
      // its caller still holds, and the mutability is what lets it write fields.
      self.borrowed = true;
      self.mutable_borrow = true;
      method->parameters().insert(method->parameters().begin(), self);
    }
    FunctionDecl* flattened = method.get();
    program.functions().push_back(std::move(method));
    program.methods().push_back(Program::MethodLink{decl.name(), method_name, flattened});
  }
}
// The methods an `impl` block provides become ordinary functions too, named for
// both the type and the interface so two interfaces can each contribute a method
// spelled the same way. The receiver is the implicit first parameter.
void desugar_impl_methods(ImplDecl& decl, Program& program) {
  // A generic block's receiver is written with type variables (`ptr Box<T>`), so
  // there is no ordinary function to emit for it: the methods stay in the block
  // as templates and are cloned once per concrete target.
  const Type target_type =
      decl.is_generic()
          ? Type::generic_type(decl.target_name(), decl.target_arguments())
          : Type::struct_type(decl.target_name());
  const Type self_type = Type::pointer_type(target_type);
  for (std::unique_ptr<FunctionDecl>& method : decl.methods()) {
    if (!method) continue;
    const std::string method_name = method->name();
    if (!decl.is_generic())
      method->set_name(decl.target_name() + "_" + decl.interface_name() + "_" + method_name);
    // `impl Drop for T` is the language's destructor hook, and only the parser
    // knows which impl block a body was written under. Marking the declaration
    // here keeps the TIR from having to re-derive the interface name.
    if (decl.interface_name() == "Drop" && method_name == "drop")
      method->mark_destructor();
    Parameter self;
    self.name = "self";
    self.type = self_type;
    self.location = method->location();
    self.borrowed = true;
    self.mutable_borrow = true;
    // A destructor may spell its receiver out - `function drop(borrow mut self)`.
    // The written parameter is the one the block would otherwise insert, so it is
    // kept and given the receiver's type rather than duplicated.
    const bool explicit_self =
        !method->parameters().empty() && method->parameters().front().name == "self";
    if (explicit_self) {
      Parameter& written = method->parameters().front();
      written.type = self_type;
      written.borrowed = true;
      written.mutable_borrow = true;
    } else {
      method->parameters().insert(method->parameters().begin(), self);
    }
    if (decl.is_generic()) continue;
    FunctionDecl* flattened = method.get();
    program.functions().push_back(std::move(method));
    program.impl_methods().push_back(Program::ImplMethodLink{
        decl.interface_name(), decl.target_name(), method_name, flattened});
  }
}
}  // namespace

namespace {

// ---------------------------------------------------------------- async/await

// A suspended function keeps its locals in the fields of a generated class. The
// two hidden fields are part of the shape a caller drives: `async_state` says
// where to resume and `async_result` holds what a finished machine produced.
constexpr const char* kAsyncStateField = "async_state";
constexpr const char* kAsyncResultField = "async_result";
constexpr long long kAsyncFinished = -1;

std::string async_state_machine_name(const std::string& function) {
  return "AsyncState_" + function;
}

std::string async_resume_label(long long suspension) {
  return "__async_resume_" + std::to_string(suspension);
}

// `self.<field>`: the machine field a hoisted binding became.
ExprPtr async_field(const SourceLocation& location, const std::string& field) {
  return std::make_unique<MemberAccessExpr>(
      location, std::make_unique<NameExpr>(location, "self"), field);
}

// The value a machine field holds before the body writes it. Every field is
// written when the machine is built, because an aggregate handed back by value
// has to be complete, and because a resume that skips code reading it must still
// see a defined value.
ExprPtr async_zero_value(const Type& type, const SourceLocation& location) {
  if (!type.is_valid()) return nullptr;
  if (type.is_bool()) return std::make_unique<BoolLiteralExpr>(location, false);
  if (type.is_float()) return std::make_unique<FloatLiteralExpr>(location, 0.0);
  if (type.is_integer()) return std::make_unique<IntegerLiteralExpr>(location, 0);
  if (type.is_pointer() || type.is_task() || type.is_channel() ||
      type.is_stream() || type.is_async_mutex() ||
      type.is_async_semaphore()) {
    // A task or a queue handle is one word wide, so a machine that keeps one
    // across a suspension keeps a null handle until it is assigned.
    return std::make_unique<IntegerLiteralExpr>(location, 0, std::string(),
                                                /*null_pointer=*/true);
  }
  if (type.is_struct() && type.has_type_arguments()) {
    // `List<int>` is one of the template's instances: like every other owning
    // shape it starts as a null owner until the body assigns it.
    return std::make_unique<IntegerLiteralExpr>(location, 0, std::string(),
                                               /*null_pointer=*/true);
  }
  if (type.is_owned_string() || type.is_adt() || type.is_owned_array() ||
      type.is_dynamic_array() || type.is_soa()) {
    // An owning value starts as a null owner: the body fills it before the
    // state is returned, and a cancellation that skips that write frees nothing.
    // An ADT is one word of storage holding the variant tag the null names.
    return std::make_unique<IntegerLiteralExpr>(location, 0, std::string(),
                                               /*null_pointer=*/true);
  }
  if (type.is_string()) return std::make_unique<StringLiteralExpr>(location, "");
  if (type.is_tuple()) {
    std::vector<ExprPtr> zeros;
    zeros.reserve(type.tuple_elements().size());
    for (const Type& element : type.tuple_elements()) {
      ExprPtr zero = async_zero_value(element, location);
      if (zero == nullptr) return nullptr;
      zeros.push_back(std::move(zero));
    }
    return std::make_unique<TupleLiteralExpr>(location, std::move(zeros));
  }
  return nullptr;
}

// Every name a pattern introduces, in source order, including nested struct
// fields, array elements, and OR alternatives.
void collect_pattern_binding_names(const Pattern& pattern,
                                   std::vector<std::string>& names) {
  if (pattern.kind == PatternKind::Binding && !pattern.binding.name.empty())
    names.push_back(pattern.binding.name);
  if (pattern.subpattern)
    collect_pattern_binding_names(*pattern.subpattern, names);
  for (const PatternPtr& element : pattern.elements)
    if (element) collect_pattern_binding_names(*element, names);
  for (const PatternField& field : pattern.fields)
    if (field.pattern) collect_pattern_binding_names(*field.pattern, names);
  if (pattern.range_lower)
    collect_pattern_binding_names(*pattern.range_lower, names);
  if (pattern.range_upper)
    collect_pattern_binding_names(*pattern.range_upper, names);
}

// Applies `rewrite` to every expression a pattern carries (constant labels and
// range bounds), so source-level rewrites reach inside pattern trees too.
template <typename Rewrite>
void rewrite_pattern_expressions(Pattern& pattern, Rewrite&& rewrite) {
  if (pattern.literal_expr) rewrite(pattern.literal_expr);
  if (pattern.subpattern)
    rewrite_pattern_expressions(*pattern.subpattern, rewrite);
  for (PatternPtr& element : pattern.elements)
    if (element) rewrite_pattern_expressions(*element, rewrite);
  for (PatternField& field : pattern.fields)
    if (field.pattern) rewrite_pattern_expressions(*field.pattern, rewrite);
  if (pattern.range_lower)
    rewrite_pattern_expressions(*pattern.range_lower, rewrite);
  if (pattern.range_upper)
    rewrite_pattern_expressions(*pattern.range_upper, rewrite);
}

// Rewrites every reference to a binding the machine now owns into the field it
// became, so the body keeps reading and writing the names it was written with.
class AsyncBindingRewriter {
 public:
  AsyncBindingRewriter(
      const std::unordered_map<const BlockStmt*,
                               std::unordered_map<std::string, std::string>>& block_bindings,
      std::unordered_set<std::string> hoisted)
      : block_bindings_(block_bindings), hoisted_(std::move(hoisted)) {}

  // Parameters are hoisted into fields of the same name, and they are in scope
  // for the whole body, so they sit below every block scope.
  void set_parameter_fields(std::unordered_map<std::string, std::string> fields) {
    parameter_fields_ = std::move(fields);
  }

  void rewrite_block(BlockStmt& block) {
    const auto found = block_bindings_.find(&block);
    scopes_.push_back(found == block_bindings_.end() ? nullptr : &found->second);
    for (StmtPtr& statement : block.statements()) rewrite_statement(statement);
    scopes_.pop_back();
  }

  // The field a name was hoisted into, or null when this scope's name is not a
  // machine binding here: a match arm's payload, or an inner declaration the
  // enclosing scope cannot see.
  const std::string* hoisted_field(const std::string& name) const {
    for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
      if (*scope == nullptr) continue;
      const auto found = (*scope)->find(name);
      if (found == (*scope)->end()) continue;
      return found->second.empty() ? nullptr : &found->second;
    }
    const auto parameter = parameter_fields_.find(name);
    if (parameter != parameter_fields_.end()) return &parameter->second;
    return nullptr;
  }

  void rewrite_statement(StmtPtr& statement) {
    if (!statement) return;
    switch (statement->kind()) {
      case Stmt::Kind::Block:
        rewrite_block(static_cast<BlockStmt&>(*statement));
        return;
      case Stmt::Kind::VariableDeclaration:
        rewrite_expression(
            static_cast<VariableDeclarationStmt&>(*statement).initializer_ref());
        return;
      case Stmt::Kind::Assignment: {
        auto& assignment = static_cast<AssignmentStmt&>(*statement);
        rewrite_expression(assignment.target_ref());
        rewrite_expression(assignment.value_ref());
        return;
      }
      case Stmt::Kind::CompoundAssignment: {
        auto& assignment = static_cast<CompoundAssignmentStmt&>(*statement);
        rewrite_expression(assignment.target_ref());
        rewrite_expression(assignment.value_ref());
        return;
      }
      case Stmt::Kind::Destructuring:
        rewrite_expression(static_cast<DestructuringStmt&>(*statement).value_ref());
        return;
      case Stmt::Kind::If: {
        auto& branch = static_cast<IfStmt&>(*statement);
        rewrite_expression(branch.condition_ref());
        rewrite_block(*branch.then_branch_ref());
        rewrite_statement(branch.else_branch_ref());
        return;
      }
      case Stmt::Kind::While: {
        auto& loop = static_cast<WhileStmt&>(*statement);
        rewrite_expression(loop.condition_ref());
        rewrite_block(*loop.body_ref());
        return;
      }
      case Stmt::Kind::For: {
        auto& loop = static_cast<ForStmt&>(*statement);
        rewrite_statement(loop.initializer_ref());
        rewrite_expression(loop.condition_ref());
        rewrite_statement(loop.step_ref());
        rewrite_block(*loop.body_ref());
        return;
      }
      case Stmt::Kind::ForIn: {
        auto& loop = static_cast<ForInStmt&>(*statement);
        rewrite_expression(loop.container_ref());
        rewrite_block(*loop.body_ref());
        return;
      }
      case Stmt::Kind::DoWhile: {
        auto& loop = static_cast<DoWhileStmt&>(*statement);
        rewrite_block(*loop.body_ref());
        rewrite_expression(loop.condition_ref());
        return;
      }
      case Stmt::Kind::Switch: {
        auto& selector = static_cast<SwitchStmt&>(*statement);
        rewrite_expression(selector.subject_ref());
        for (SwitchCase& arm : selector.cases()) {
          std::unordered_map<std::string, std::string> arm_scope;
          if (arm.pattern) {
            rewrite_pattern_expressions(
                *arm.pattern,
                [&](ExprPtr& expression) { rewrite_expression(expression); });
            std::vector<std::string> names;
            collect_pattern_binding_names(*arm.pattern, names);
            for (const std::string& name : names) arm_scope[name] = std::string();
          }
          if (arm.label) rewrite_expression(arm.label);
          scopes_.push_back(&arm_scope);
          if (arm.guard) rewrite_expression(arm.guard);
          if (arm.body) rewrite_block(*arm.body);
          scopes_.pop_back();
        }
        return;
      }
      case Stmt::Kind::Match: {
        auto& selector = static_cast<MatchStmt&>(*statement);
        rewrite_expression(selector.subject_ref());
        for (MatchStmtArm& arm : selector.arms()) {
          std::unordered_map<std::string, std::string> arm_scope;
          if (arm.pattern) {
            rewrite_pattern_expressions(
                *arm.pattern,
                [&](ExprPtr& expression) { rewrite_expression(expression); });
            std::vector<std::string> names;
            collect_pattern_binding_names(*arm.pattern, names);
            for (const std::string& name : names) arm_scope[name] = std::string();
          }
          scopes_.push_back(&arm_scope);
          if (arm.guard) rewrite_expression(arm.guard);
          if (arm.body) rewrite_block(*arm.body);
          scopes_.pop_back();
        }
        return;
      }
      case Stmt::Kind::Label:
        rewrite_statement(static_cast<LabelStmt&>(*statement).body_ref());
        return;
      case Stmt::Kind::Verify: {
        auto& verify = static_cast<VerifyStmt&>(*statement);
        for (VerifyClause& clause : verify.clauses())
          rewrite_expression(clause.condition);
        return;
      }
      case Stmt::Kind::Return:
        rewrite_expression(static_cast<ReturnStmt&>(*statement).value_ref());
        return;
      case Stmt::Kind::DeferredCleanup:
        rewrite_expression(
            static_cast<DeferredCleanupStmt&>(*statement).expression_ref());
        return;
      case Stmt::Kind::TaskScope:
        rewrite_block(*static_cast<TaskScopeStmt&>(*statement).body_ref());
        return;
      case Stmt::Kind::StreamFor:
        rewrite_block(*static_cast<StreamForStmt&>(*statement).body_ref());
        return;
      case Stmt::Kind::Timeout: {
        auto& region = static_cast<TimeoutStmt&>(*statement);
        rewrite_expression(region.duration_ref());
        rewrite_block(*region.body_ref());
        return;
      }
      case Stmt::Kind::Expression:
        rewrite_expression(static_cast<ExprStmt&>(*statement).expr_ref());
        return;
      case Stmt::Kind::Fallback:
        rewrite_expression(static_cast<FallbackStmt&>(*statement).value_ref());
        return;
      case Stmt::Kind::Resolve:
        rewrite_expression(static_cast<ResolveStmt&>(*statement).value_ref());
        return;
      case Stmt::Kind::Break:
      case Stmt::Kind::Continue:
      case Stmt::Kind::Goto:
      case Stmt::Kind::Seal:
        return;
    }
  }

  void rewrite_expression(ExprPtr& expression) {
    if (!expression) return;
    switch (expression->kind()) {
      case Expr::Kind::Name: {
        auto& name = static_cast<NameExpr&>(*expression);
        const std::string* field = hoisted_field(name.name());
        if (field == nullptr) return;
        expression = async_field(name.location(), *field);
        return;
      }
      case Expr::Kind::Await:
        rewrite_expression(static_cast<AwaitExpr&>(*expression).operand_ref());
        return;
      case Expr::Kind::Propagate:
        rewrite_expression(
            static_cast<PropagateExpr&>(*expression).operand_ref());
        return;
      case Expr::Kind::Launch: {
        auto& launched = static_cast<LaunchExpr&>(*expression);
        rewrite_expression(launched.call_mut().receiver_ref());
        for (ExprPtr& argument : launched.call_mut().arguments_mut())
          rewrite_expression(argument);
        return;
      }
      case Expr::Kind::Unary:
        rewrite_expression(static_cast<UnaryExpr&>(*expression).operand_ref());
        return;
      case Expr::Kind::Binary: {
        auto& binary = static_cast<BinaryExpr&>(*expression);
        rewrite_expression(binary.lhs_ref());
        rewrite_expression(binary.rhs_ref());
        return;
      }
      case Expr::Kind::Conditional: {
        auto& conditional = static_cast<ConditionalExpr&>(*expression);
        rewrite_expression(conditional.condition_ref());
        rewrite_expression(conditional.then_ref());
        rewrite_expression(conditional.else_ref());
        return;
      }
      case Expr::Kind::Readonly:
        rewrite_expression(
            static_cast<ReadonlyExpr&>(*expression).operand_ref());
        return;
      case Expr::Kind::Old:
        rewrite_expression(static_cast<OldExpr&>(*expression).operand_ref());
        return;
      case Expr::Kind::Result:
        return;
      case Expr::Kind::Cast:
        rewrite_expression(static_cast<CastExpr&>(*expression).operand_ref());
        return;
      case Expr::Kind::Index: {
        auto& index = static_cast<IndexExpr&>(*expression);
        rewrite_expression(index.base_ref());
        rewrite_expression(index.index_ref());
        return;
      }
      case Expr::Kind::MemberAccess:
        rewrite_expression(static_cast<MemberAccessExpr&>(*expression).base_ref());
        return;
      case Expr::Kind::Call: {
        auto& call = static_cast<CallExpr&>(*expression);
        // A name before a dot is read as part of the call, so `self.method(...)`
        // arrives as the callee string `self.method`. The head is a receiver,
        // not a name: splitting it here is what lets the rewrite below project
        // it onto the machine's field before method resolution runs.
        if (call.receiver() == nullptr && call.callee_expr() == nullptr) {
          const std::size_t last_dot = call.callee().rfind('.');
          if (last_dot != std::string::npos) {
            const std::string head = call.callee().substr(0, last_dot);
            const std::size_t first_dot = head.find('.');
            const std::string root =
                first_dot == std::string::npos ? head : head.substr(0, first_dot);
            if (hoisted_.find(root) != hoisted_.end()) {
              // The root is a plain name here; the rewrite below turns it into
              // the machine field, so it must not be projected twice.
              ExprPtr chain =
                  std::make_unique<NameExpr>(call.location(), root);
              if (first_dot != std::string::npos) {
                std::size_t pos = first_dot + 1;
                while (pos <= head.size()) {
                  const std::size_t next_dot = head.find('.', pos);
                  const std::string field_name =
                      next_dot == std::string::npos
                          ? head.substr(pos)
                          : head.substr(pos, next_dot - pos);
                  chain = std::make_unique<MemberAccessExpr>(
                      call.location(), std::move(chain), field_name);
                  if (next_dot == std::string::npos) break;
                  pos = next_dot + 1;
                }
              }
              call.set_receiver(std::move(chain));
              call.set_callee(call.callee().substr(last_dot + 1));
            }
          }
        }
        // `value.method(...)` is an indirect call through the member access, so
        // the receiver sits inside the callee expression rather than beside it.
        rewrite_expression(call.callee_expr_ref());
        rewrite_expression(call.receiver_ref());
        for (ExprPtr& argument : call.arguments_mut()) rewrite_expression(argument);
        return;
      }
      case Expr::Kind::StructInit: {
        auto& init = static_cast<StructInitExpr&>(*expression);
        for (auto& field : init.field_inits_mut()) rewrite_expression(field.second);
        for (ExprPtr& positional : init.positional_inits_mut())
          rewrite_expression(positional);
        return;
      }
      case Expr::Kind::ArrayLiteral:
        for (ExprPtr& element :
             static_cast<ArrayLiteralExpr&>(*expression).elements_mut()) {
          rewrite_expression(element);
        }
        return;
      case Expr::Kind::TupleLiteral:
        for (ExprPtr& element :
             static_cast<TupleLiteralExpr&>(*expression).elements_mut()) {
          rewrite_expression(element);
        }
        return;
      case Expr::Kind::Attempt: {
        auto& attempt = static_cast<AttemptExpr&>(*expression);
        rewrite_expression(attempt.subject_ref());
        if (attempt.form() == AttemptForm::Grouped) rewrite_block(attempt.body_ref());
        for (AttemptArm& arm : attempt.arms_mut()) {
          if (arm.body) rewrite_statement(arm.body);
        }
        return;
      }
      case Expr::Kind::Is:
        rewrite_expression(static_cast<IsExpr&>(*expression).subject_ref());
        return;
      case Expr::Kind::Match: {
        auto& match = static_cast<MatchExpr&>(*expression);
        rewrite_expression(match.subject_ref());
        for (MatchArm& arm : match.arms()) {
          // An arm's payload exists only inside that arm, so it hides any machine
          // field of the same name until the arm body ends.
          std::unordered_map<std::string, std::string> arm_scope;
          if (arm.pattern) {
            rewrite_pattern_expressions(
                *arm.pattern,
                [&](ExprPtr& expression) { rewrite_expression(expression); });
            std::vector<std::string> names;
            collect_pattern_binding_names(*arm.pattern, names);
            for (const std::string& name : names) arm_scope[name] = std::string();
          }
          for (const MatchPatternBinding& binding : arm.pattern_bindings)
            arm_scope[binding.name] = std::string();
          scopes_.push_back(&arm_scope);
          if (arm.guard) rewrite_expression(arm.guard);
          rewrite_expression(arm.body);
          scopes_.pop_back();
        }
        return;
      }
      case Expr::Kind::IntegerLiteral:
      case Expr::Kind::FloatLiteral:
      case Expr::Kind::CharLiteral:
      case Expr::Kind::StringLiteral:
      case Expr::Kind::BoolLiteral:
      case Expr::Kind::Closure:
        return;
    }
  }

 private:
  const std::unordered_map<const BlockStmt*,
                           std::unordered_map<std::string, std::string>>& block_bindings_;
  std::vector<const std::unordered_map<std::string, std::string>*> scopes_;
  std::unordered_map<std::string, std::string> parameter_fields_;
  std::unordered_set<std::string> hoisted_;
};

struct AsyncMachineField {
  std::string name;
  Type type;
  // The value the field starts with: the argument the parameter was passed, or
  // the zero of a local's type.
  ExprPtr initial;
  // A receiver or a `borrow ptr` binding is held by address: the machine keeps
  // the pointer but does not release it when the machine dies.
  bool borrowed = false;
  bool mutable_borrow = false;
};

StmtPtr async_finish_machine(const SourceLocation& location) {
  return std::make_unique<AssignmentStmt>(
      location, async_field(location, kAsyncStateField),
      std::make_unique<IntegerLiteralExpr>(location, kAsyncFinished));
}

// Lowers one `async` function into two ordinary declarations. The generated class
// is the machine: the hidden state, the parameters and every binding the body
// declares at its own level become fields, so they survive the return an `await`
// performs. The body itself becomes the machine's `resume` method, which opens
// with a `switch` on the saved state and one `goto` per suspension point. The
// function the program declared stays a factory: it builds the machine, stores the
// arguments in it and returns it by value.
// One binding the body declares, in the field of the machine that now holds it.
// A nested declaration can reuse a top-level name, and then the two must not
// share one word: the inner binding gets a field name of its own.
struct AsyncHoistedLocal {
  const VariableDeclarationStmt* declaration = nullptr;
  std::string field;
};

// Records, for every block of the body, which field each name it declares
// became. Locals declared inside an `if`, a loop, a `switch` or a timed region
// are hoisted like top-level ones: a resume jumps past their declaration, so a
// stack local would hold uninitialized storage after the label.
void collect_async_locals(
    BlockStmt& body, std::unordered_set<std::string>& used_fields,
    std::unordered_map<const BlockStmt*,
                       std::unordered_map<std::string, std::string>>& block_bindings,
    std::vector<AsyncHoistedLocal>& locals) {
  std::function<void(BlockStmt&)> walk_block;
  std::function<void(Stmt&)> walk_statement;
  std::function<void(Expr*)> walk_expression;

  const auto field_for = [&](const std::string& name) {
    std::string field = name;
    int suffix = 1;
    while (!used_fields.insert(field).second) {
      ++suffix;
      field = name + "__" + std::to_string(suffix);
    }
    return field;
  };

  std::function<void(BlockStmt&, std::unordered_map<std::string, std::string>&)>
      collect_shadowed_names;
  collect_shadowed_names = [&](BlockStmt& block,
                               std::unordered_map<std::string, std::string>& names) {
    for (StmtPtr& statement : block.statements()) {
      if (!statement) continue;
      if (statement->kind() == Stmt::Kind::VariableDeclaration) {
        auto& declaration = static_cast<VariableDeclarationStmt&>(*statement);
        names[declaration.name()] = std::string();
      }
      BlockStmt* nested = nullptr;
      switch (statement->kind()) {
        case Stmt::Kind::Block:
          nested = static_cast<BlockStmt*>(statement.get());
          break;
        case Stmt::Kind::While:
          nested = static_cast<WhileStmt&>(*statement).body_ref().get();
          break;
        case Stmt::Kind::For:
          nested = static_cast<ForStmt&>(*statement).body_ref().get();
          break;
        case Stmt::Kind::ForIn:
          nested = static_cast<ForInStmt&>(*statement).body_ref().get();
          break;
        case Stmt::Kind::DoWhile:
          nested = static_cast<DoWhileStmt&>(*statement).body_ref().get();
          break;
        case Stmt::Kind::Timeout:
          nested = static_cast<TimeoutStmt&>(*statement).body_ref().get();
          break;
        case Stmt::Kind::If: {
          auto& branch = static_cast<IfStmt&>(*statement);
          collect_shadowed_names(*branch.then_branch_ref(), names);
          if (branch.has_else() &&
              branch.else_branch_ref()->kind() == Stmt::Kind::Block)
            collect_shadowed_names(
                *static_cast<BlockStmt*>(branch.else_branch_ref().get()), names);
          break;
        }
        default:
          break;
      }
      if (nested != nullptr) collect_shadowed_names(*nested, names);
    }
  };

  int depth = 0;
  walk_block = [&](BlockStmt& block) {
    const bool top_level_block = depth == 0;
    ++depth;
    auto& names = block_bindings[&block];
    for (StmtPtr& statement : block.statements()) {
      if (!statement) continue;
      if (statement->kind() == Stmt::Kind::VariableDeclaration) {
        auto& declaration = static_cast<VariableDeclarationStmt&>(*statement);
        // A binding without a type cannot be stored in the machine. At the top
        // level that is an error, as it always was; deeper down the binding stays
        // a stack local until the program annotates it.
        const bool hoistable =
            declaration.has_annotation() &&
            async_zero_value(declaration.annotation(), declaration.location()) !=
                nullptr;
        if (hoistable || top_level_block) {
          const std::string field = field_for(declaration.name());
          names[declaration.name()] = field;
          locals.push_back(AsyncHoistedLocal{&declaration, field});
        }
      }
      walk_statement(*statement);
    }
    --depth;
  };

  walk_expression = [&](Expr* expression) {
    if (expression == nullptr) return;
    switch (expression->kind()) {
      case Expr::Kind::Propagate:
        walk_expression(
            static_cast<PropagateExpr&>(*expression).operand_ref().get());
        return;
      case Expr::Kind::Attempt: {
        auto& attempt = static_cast<AttemptExpr&>(*expression);
        walk_expression(attempt.subject_ref().get());
        if (attempt.form() == AttemptForm::Grouped) {
          // A grouped attempt is an expression, and an expression cannot suspend,
          // so its bindings never cross an await: they stay local, and the scope
          // keeps them from resolving to a machine field of the same name.
          auto& shadow = block_bindings[&attempt.body_ref()];
          collect_shadowed_names(attempt.body_ref(), shadow);
        }
        for (AttemptArm& arm : attempt.arms_mut()) {
          if (arm.body) walk_statement(*arm.body);
        }
        return;
      }
      case Expr::Kind::Is: {
        auto& test = static_cast<IsExpr&>(*expression);
        walk_expression(test.subject_ref().get());
        if (PatternPtr& pattern = test.pattern_ref()) {
          rewrite_pattern_expressions(
              *pattern, [&](ExprPtr& e) { walk_expression(e.get()); });
        }
        return;
      }
      case Expr::Kind::Match: {
        auto& match = static_cast<MatchExpr&>(*expression);
        walk_expression(match.subject_ref().get());
        for (MatchArm& arm : match.arms()) {
          if (arm.pattern) {
            rewrite_pattern_expressions(
                *arm.pattern, [&](ExprPtr& e) { walk_expression(e.get()); });
          }
          walk_expression(arm.guard.get());
          walk_expression(arm.body.get());
        }
        return;
      }
      default:
        return;
    }
  };

  walk_statement = [&](Stmt& statement) {
    switch (statement.kind()) {
      case Stmt::Kind::Block:
        walk_block(static_cast<BlockStmt&>(statement));
        return;
      case Stmt::Kind::If: {
        auto& branch = static_cast<IfStmt&>(statement);
        walk_expression(branch.condition_ref().get());
        walk_block(*branch.then_branch_ref());
        if (branch.has_else()) walk_statement(*branch.else_branch_ref());
        return;
      }
      case Stmt::Kind::While: {
        auto& loop = static_cast<WhileStmt&>(statement);
        walk_expression(loop.condition_ref().get());
        walk_block(*loop.body_ref());
        return;
      }
      case Stmt::Kind::For: {
        auto& loop = static_cast<ForStmt&>(statement);
        if (loop.initializer_ref()) walk_statement(*loop.initializer_ref());
        walk_expression(loop.condition_ref().get());
        if (loop.step_ref()) walk_statement(*loop.step_ref());
        walk_block(*loop.body_ref());
        return;
      }
      case Stmt::Kind::ForIn: {
        auto& loop = static_cast<ForInStmt&>(statement);
        walk_expression(loop.container_ref().get());
        walk_block(*loop.body_ref());
        return;
      }
      case Stmt::Kind::DoWhile: {
        auto& loop = static_cast<DoWhileStmt&>(statement);
        walk_block(*loop.body_ref());
        walk_expression(loop.condition_ref().get());
        return;
      }
      case Stmt::Kind::Switch: {
        auto& selector = static_cast<SwitchStmt&>(statement);
        walk_expression(selector.subject_ref().get());
        for (SwitchCase& arm : selector.cases()) {
          if (arm.pattern) {
            rewrite_pattern_expressions(
                *arm.pattern, [&](ExprPtr& e) { walk_expression(e.get()); });
          }
          if (arm.label) walk_expression(arm.label.get());
          walk_expression(arm.guard.get());
          if (arm.body) walk_block(*arm.body);
        }
        return;
      }
      case Stmt::Kind::Match: {
        auto& selector = static_cast<MatchStmt&>(statement);
        walk_expression(selector.subject_ref().get());
        for (MatchStmtArm& arm : selector.arms()) {
          if (arm.pattern) {
            rewrite_pattern_expressions(
                *arm.pattern, [&](ExprPtr& e) { walk_expression(e.get()); });
          }
          walk_expression(arm.guard.get());
          if (arm.body) walk_block(*arm.body);
        }
        return;
      }
      case Stmt::Kind::Label:
        walk_statement(*static_cast<LabelStmt&>(statement).body_ref());
        return;
      case Stmt::Kind::Timeout: {
        auto& region = static_cast<TimeoutStmt&>(statement);
        walk_expression(region.duration_ref().get());
        walk_block(*region.body_ref());
        return;
      }
      case Stmt::Kind::TaskScope:
        walk_block(*static_cast<TaskScopeStmt&>(statement).body_ref());
        return;
      case Stmt::Kind::StreamFor:
        walk_block(*static_cast<StreamForStmt&>(statement).body_ref());
        return;
      case Stmt::Kind::VariableDeclaration:
        walk_expression(
            static_cast<VariableDeclarationStmt&>(statement).initializer_ref().get());
        return;
      case Stmt::Kind::Assignment: {
        auto& assignment = static_cast<AssignmentStmt&>(statement);
        walk_expression(assignment.target_ref().get());
        walk_expression(assignment.value_ref().get());
        return;
      }
      case Stmt::Kind::CompoundAssignment: {
        auto& assignment = static_cast<CompoundAssignmentStmt&>(statement);
        walk_expression(assignment.target_ref().get());
        walk_expression(assignment.value_ref().get());
        return;
      }
      case Stmt::Kind::Destructuring:
        walk_expression(
            static_cast<DestructuringStmt&>(statement).value_ref().get());
        return;
      case Stmt::Kind::Verify: {
        auto& verify = static_cast<VerifyStmt&>(statement);
        for (VerifyClause& clause : verify.clauses())
          walk_expression(clause.condition.get());
        return;
      }
      case Stmt::Kind::Return:
        walk_expression(static_cast<ReturnStmt&>(statement).value_ref().get());
        return;
      case Stmt::Kind::Expression:
        walk_expression(static_cast<ExprStmt&>(statement).expr_ref().get());
        return;
      case Stmt::Kind::DeferredCleanup:
        walk_expression(
            static_cast<DeferredCleanupStmt&>(statement).expression_ref().get());
        return;
      case Stmt::Kind::Fallback:
        walk_expression(static_cast<FallbackStmt&>(statement).value_ref().get());
        return;
      case Stmt::Kind::Resolve:
        walk_expression(static_cast<ResolveStmt&>(statement).value_ref().get());
        return;
      case Stmt::Kind::Break:
      case Stmt::Kind::Continue:
      case Stmt::Kind::Goto:
      case Stmt::Kind::Seal:
        return;
    }
  };

  walk_block(body);
}

// Finds the first `verify` scope inside a statement tree, including nested
// blocks. The coroutine transform rewrites locals into state-machine fields, so
// a verification obligation must be rejected before the body is taken apart.
bool find_verify_statement(const Stmt& statement, SourceLocation& where) {
  std::function<bool(const Stmt&)> search = [&](const Stmt& current) -> bool {
    switch (current.kind()) {
      case Stmt::Kind::Verify:
        where = current.location();
        return true;
      case Stmt::Kind::Block: {
        for (const StmtPtr& child :
             static_cast<const BlockStmt&>(current).statements()) {
          if (child && search(*child)) return true;
        }
        return false;
      }
      case Stmt::Kind::If: {
        const auto& branch = static_cast<const IfStmt&>(current);
        if (branch.has_else() && branch.else_branch() &&
            search(*branch.else_branch()))
          return true;
        return search(branch.then_branch());
      }
      case Stmt::Kind::While:
        return search(static_cast<const WhileStmt&>(current).body());
      case Stmt::Kind::For: {
        const auto& loop = static_cast<const ForStmt&>(current);
        if (loop.initializer() && search(*loop.initializer())) return true;
        if (loop.step() && search(*loop.step())) return true;
        return search(loop.body());
      }
      case Stmt::Kind::ForIn:
        return search(static_cast<const ForInStmt&>(current).body());
      case Stmt::Kind::DoWhile:
        return search(static_cast<const DoWhileStmt&>(current).body());
      case Stmt::Kind::Switch: {
        for (const SwitchCase& arm : static_cast<const SwitchStmt&>(current).cases()) {
          if (arm.body && search(*arm.body)) return true;
        }
        return false;
      }
      case Stmt::Kind::Match: {
        for (const MatchStmtArm& arm : static_cast<const MatchStmt&>(current).arms()) {
          if (arm.body && search(*arm.body)) return true;
        }
        return false;
      }
      case Stmt::Kind::Label: {
        const Stmt* labeled = static_cast<const LabelStmt&>(current).body();
        return labeled != nullptr && search(*labeled);
      }
      case Stmt::Kind::Timeout:
        return search(static_cast<const TimeoutStmt&>(current).body());
      case Stmt::Kind::TaskScope:
        return search(static_cast<const TaskScopeStmt&>(current).body());
      case Stmt::Kind::StreamFor:
        return search(static_cast<const StreamForStmt&>(current).body());
      default:
        return false;
    }
  };
  return search(statement);
}

void desugar_async_function(FunctionDecl& function, Program& program,
                            DiagnosticEngine& diagnostics) {
  if (!function.has_body()) return;
  const SourceLocation location = function.location();
  SourceLocation verify_location;
  if (find_verify_statement(function.body(), verify_location)) {
    diagnostics.error(diag::kInvalidVerifyContext, verify_location,
                      "'verify' is not supported in an async function; the "
                      "coroutine transform would rewrite the verified locals");
    return;
  }

  // A method's receiver is a `borrow ptr` (or `borrow mut ptr`) to the
  // instance. It is hoisted like every other parameter: the machine is the
  // compiler's own state struct, which may hold a pointer, so the receiver
  // survives every suspension and the body reads it back through `self.self`.

  const Type result_type = function.return_type();
  const bool has_result = !result_type.is_void();
  bool supported = true;

  std::vector<AsyncMachineField> fields;
  std::unordered_set<std::string> hoisted;
  for (const Parameter& parameter : function.parameters()) {
    if (!async_zero_value(parameter.type, parameter.location)) {
      diagnostics.error(diag::kAsyncUnsupported, parameter.location,
                        "'async' cannot keep parameter '" + parameter.name +
                            "' of type '" + parameter.type.to_string() +
                            "' across an 'await'");
      supported = false;
      continue;
    }
    fields.push_back(AsyncMachineField{
        parameter.name, parameter.type,
        std::make_unique<NameExpr>(parameter.location, parameter.name),
        parameter.borrowed, parameter.mutable_borrow});
    hoisted.insert(parameter.name);
  }
  std::unordered_map<const BlockStmt*,
                     std::unordered_map<std::string, std::string>>
      block_bindings;
  std::unordered_map<const VariableDeclarationStmt*, std::string> declared_fields;
  std::vector<AsyncHoistedLocal> locals;
  {
    std::unordered_set<std::string> used_fields;
    for (const AsyncMachineField& field : fields) used_fields.insert(field.name);
    collect_async_locals(function.body_ref(), used_fields, block_bindings, locals);
  }
  for (const AsyncHoistedLocal& local : locals) {
    const VariableDeclarationStmt& declaration = *local.declaration;
    if (!declaration.has_annotation() ||
        !async_zero_value(declaration.annotation(), declaration.location())) {
      diagnostics.error(
          diag::kAsyncUnsupported, declaration.location(),
          "'async' cannot keep '" + declaration.name() +
              "' across an 'await'; give the binding a scalar type annotation");
      supported = false;
      continue;
    }
    declared_fields.emplace(&declaration, local.field);
    fields.push_back(AsyncMachineField{local.field, declaration.annotation(),
                                       async_zero_value(declaration.annotation(),
                                                        declaration.location())});
  }
  if (has_result && !async_zero_value(result_type, location)) {
    diagnostics.error(diag::kAsyncUnsupported, location,
                      "'async' cannot hold a return value of type '" +
                          result_type.to_string() + "' in its state machine");
    supported = false;
  }
  if (!supported) return;

  // The body is about to be taken apart, so every name it mentions is replaced by
  // the machine field that now holds the binding.
  std::unordered_map<std::string, Type> hoisted_types;
  std::vector<std::string> hoisted_task_fields;
  for (const AsyncMachineField& field : fields) {
    hoisted_types.emplace(field.name, field.type);
    hoisted.insert(field.name);
    if (field.type.is_task()) hoisted_task_fields.push_back(field.name);
  }
  AsyncBindingRewriter binding_rewriter(block_bindings, hoisted);
  {
    std::unordered_map<std::string, std::string> parameter_fields;
    for (const Parameter& parameter : function.parameters())
      parameter_fields.emplace(parameter.name, parameter.name);
    binding_rewriter.set_parameter_fields(std::move(parameter_fields));
  }

  BlockStmt& body = function.body_ref();
  std::vector<StmtPtr>& statements = body.statements();

  // Timed regions opened by this machine, in creation order.
  std::vector<std::string> timeout_fields;

  auto emit_release_task_fields = [&](std::vector<StmtPtr>& out,
                                      const SourceLocation& where) {
    // Every open timed region closes before the machine finishes, so an early
    // return or a cancelled suspension still propagates its deadline. Exiting a
    // region that was already closed (null handle) is a no-op.
    for (const std::string& region_field : timeout_fields) {
      std::vector<ExprPtr> exit_args;
      exit_args.push_back(async_field(where, region_field));
      out.push_back(std::make_unique<ExprStmt>(
          where, std::make_unique<CallExpr>(where, "task.__timeout_exit",
                                            std::move(exit_args))));
      out.push_back(std::make_unique<AssignmentStmt>(
          where, async_field(where, region_field),
          std::make_unique<IntegerLiteralExpr>(where, 0, std::string(),
                                              /*null_pointer=*/true)));
    }
    for (const std::string& task_field : hoisted_task_fields) {
      std::vector<ExprPtr> rel_args;
      rel_args.push_back(async_field(where, task_field));
      out.push_back(std::make_unique<ExprStmt>(
          where, std::make_unique<CallExpr>(where, "task.release",
                                            std::move(rel_args))));
      out.push_back(std::make_unique<AssignmentStmt>(
          where, async_field(where, task_field),
          std::make_unique<IntegerLiteralExpr>(where, 0, std::string(),
                                               /*null_pointer=*/true)));
    }
  };

  // A direct `await mutex.lock(m)` or `await semaphore.acquire(s)` hands
  // ownership to the coroutine before it resumes. If cancellation wins the race
  // with that hand-off, the cancel guard must return the lock/permit before the
  // awaited token is released.
  struct SyncHandoffRollback {
    int32_t kind = -1;
    std::string resource_field;
  };

  auto emit_cancel_guard = [&](std::vector<StmtPtr>& out,
                               const SourceLocation& where,
                               const std::string& temp_handle_field,
                               const SyncHandoffRollback* rollback,
                               const std::string& rollback_handle_field) {
    auto cancel_block = std::make_unique<BlockStmt>(where);
    // Return a handed-off lock/permit while the awaited token handle is still
    // alive; releasing the token first can free it before its status is read.
    if (rollback != nullptr && rollback->kind >= 0 &&
        !rollback->resource_field.empty() &&
        !rollback_handle_field.empty()) {
      std::vector<ExprPtr> rollback_args;
      rollback_args.push_back(async_field(where, rollback_handle_field));
      rollback_args.push_back(async_field(where, rollback->resource_field));
      rollback_args.push_back(std::make_unique<IntegerLiteralExpr>(
          where, rollback->kind));
      cancel_block->statements().push_back(std::make_unique<ExprStmt>(
          where, std::make_unique<CallExpr>(
                     where, "task.__rollback_handoff",
                     std::move(rollback_args))));
    }
    if (!temp_handle_field.empty()) {
      std::vector<ExprPtr> rel_args;
      rel_args.push_back(async_field(where, temp_handle_field));
      cancel_block->statements().push_back(std::make_unique<ExprStmt>(
          where, std::make_unique<CallExpr>(where, "task.__release_raw",
                                            std::move(rel_args))));
    }
    emit_release_task_fields(cancel_block->statements(), where);
    cancel_block->statements().push_back(async_finish_machine(where));
    cancel_block->statements().push_back(
        std::make_unique<ReturnStmt>(where, nullptr));
    out.push_back(std::make_unique<IfStmt>(
        where,
        std::make_unique<CallExpr>(where, "task.__check_cancel",
                                   std::vector<ExprPtr>{}),
        std::move(cancel_block), nullptr));
  };

  long long suspension = 0;
  long long stream_for_states = 0;
  long long timeout_regions = 0;
  const auto where_of = [](const Stmt& statement) { return statement.location(); };
  std::vector<AsyncMachineField> extra_fields;
  // Timed regions opened inside the innermost loop: a `break` or `continue`
  // leaves the loop past the region's own exit, so the exit runs first.
  std::vector<std::vector<std::string>> loop_timeouts;

  auto emit_await_suspension = [&](std::vector<StmtPtr>& out,
                                   const SourceLocation& where,
                                   ExprPtr awaited_operand,
                                   ExprPtr value_target,
                                   const Type& expected_value_type) {
    ++suspension;
    const std::string handle_field =
        "__await_h_" + std::to_string(suspension);
    extra_fields.push_back(AsyncMachineField{
        handle_field, Type::int_type(),
        std::make_unique<IntegerLiteralExpr>(where, 0)});

    // A temporary Task<T> expression (launch ..., task.sleep(...), etc.) is
    // owned by this await point and released once resumed or cancelled.
    // A name, a field and an element of a container all name a handle the body
    // already owns or borrows. `await tasks[i]` waits on an element the array
    // owns, so releasing it here would destroy storage the array still holds.
    const bool owns_temporary =
        awaited_operand != nullptr &&
        awaited_operand->kind() != Expr::Kind::Name &&
        awaited_operand->kind() != Expr::Kind::MemberAccess &&
        awaited_operand->kind() != Expr::Kind::Index;
    const std::string temp_field = owns_temporary ? handle_field : std::string{};

    SyncHandoffRollback rollback;
    ExprPtr captured_resource;
    if (awaited_operand && awaited_operand->kind() == Expr::Kind::Call) {
      auto& call = static_cast<CallExpr&>(*awaited_operand);
      if (call.receiver() == nullptr && call.callee_expr() == nullptr &&
          call.arguments().size() == 1) {
        int32_t kind = -1;
        if (call.callee() == "mutex.lock") {
          kind = 0;
        } else if (call.callee() == "semaphore.acquire") {
          kind = 1;
        }
        if (kind >= 0) {
          const std::string resource_field =
              "__rollback_r_" + std::to_string(suspension);
          const Type resource_type = kind == 0 ? Type::async_mutex_type()
                                               : Type::async_semaphore_type();
          ExprPtr initial = async_zero_value(resource_type, where);
          if (initial) {
            extra_fields.push_back(AsyncMachineField{
                resource_field, resource_type, std::move(initial)});
            rollback.kind = kind;
            rollback.resource_field = resource_field;
            // Capture the resource expression once, before suspension. Aliases,
            // indexed elements and call results would otherwise be re-evaluated
            // (or unavailable) in the cancel guard after resumption.
            captured_resource = std::move(call.arguments_mut()[0]);
            call.arguments_mut()[0] = async_field(where, resource_field);
          }
        }
      }
    }

    if (captured_resource) {
      out.push_back(std::make_unique<AssignmentStmt>(
          where, async_field(where, rollback.resource_field),
          std::move(captured_resource)));
    }

    // 1. Evaluate the operand and obtain its raw handle (or 0 for plain awaits).
    std::vector<ExprPtr> prep_args;
    prep_args.push_back(std::move(awaited_operand));
    ExprPtr prepare_call;
    if (value_target != nullptr) {
      prepare_call = std::make_unique<CallExpr>(
          where, "task.__await_prepare_val", std::move(prep_args),
          expected_value_type);
    } else {
      prepare_call = std::make_unique<CallExpr>(
          where, "task.__await_prepare_stmt", std::move(prep_args));
    }
    out.push_back(std::make_unique<AssignmentStmt>(
        where, async_field(where, handle_field), std::move(prepare_call)));

    // 2. Register continuation with scheduler if the target is not yet done.
    std::vector<ExprPtr> susp_args;
    susp_args.push_back(async_field(where, handle_field));
    auto suspend_block = std::make_unique<BlockStmt>(where);
    suspend_block->statements().push_back(std::make_unique<AssignmentStmt>(
        where, async_field(where, kAsyncStateField),
        std::make_unique<IntegerLiteralExpr>(where, suspension)));
    auto suspend_return = std::make_unique<ReturnStmt>(where, nullptr);
    suspend_return->set_suspends_machine(true);
    suspend_block->statements().push_back(std::move(suspend_return));
    out.push_back(std::make_unique<IfStmt>(
        where,
        std::make_unique<CallExpr>(where, "task.__await_suspend",
                                   std::move(susp_args)),
        std::move(suspend_block), nullptr));

    // 3. Resumption label, cooperative cancellation check, and result extraction.
    out.push_back(std::make_unique<LabelStmt>(
        where, async_resume_label(suspension), nullptr));
    emit_cancel_guard(out, where, temp_field, &rollback, handle_field);

    std::vector<ExprPtr> ext_args;
    ext_args.push_back(async_field(where, handle_field));
    if (value_target != nullptr) {
      out.push_back(std::make_unique<AssignmentStmt>(
          where, std::move(value_target),
          std::make_unique<CallExpr>(where, "task.__await_extract",
                                     std::move(ext_args),
                                     expected_value_type)));
    } else {
      out.push_back(std::make_unique<ExprStmt>(
          where, std::make_unique<CallExpr>(where, "task.__await_finish",
                                            std::move(ext_args))));
    }
    // Keep the awaited handle alive across the second guard: a cancellation
    // arriving between extraction and the body still needs to roll back a
    // handed-off lock/permit and release the temporary.
    emit_cancel_guard(out, where, temp_field, &rollback, handle_field);
    if (owns_temporary) {
      std::vector<ExprPtr> rel_args;
      rel_args.push_back(async_field(where, handle_field));
      out.push_back(std::make_unique<ExprStmt>(
          where, std::make_unique<CallExpr>(where, "task.__release_raw",
                                            std::move(rel_args))));
    }
  };

  // `task.join` and `task.select` are expanded here, where suspension points
  // are: the language cannot suspend inside an expression, so a combinator
  // becomes a multi-wait followed by one extraction per handle. The handles
  // must be named, because the extraction after the resumption reads them
  // again and a `launch` temporary would no longer exist.
  auto combinator_call = [](const ExprPtr& operand) -> const CallExpr* {
    if (!operand || operand->kind() != Expr::Kind::Call) return nullptr;
    const auto& call = static_cast<const CallExpr&>(*operand);
    if (call.receiver() != nullptr || call.callee_expr() != nullptr)
      return nullptr;
    if (call.callee() == "task.join" || call.callee() == "task.select")
      return &call;
    return nullptr;
  };

  auto clone_handle = [&](const Expr& handle) -> ExprPtr {
    if (handle.kind() == Expr::Kind::Name) {
      const auto& name = static_cast<const NameExpr&>(handle);
      if (hoisted.find(name.name()) != hoisted.end())
        return async_field(handle.location(), name.name());
      return std::make_unique<NameExpr>(handle.location(), name.name());
    }
    if (handle.kind() == Expr::Kind::MemberAccess) {
      const auto& member = static_cast<const MemberAccessExpr&>(handle);
      if (member.base().kind() != Expr::Kind::Name) return nullptr;
      const auto& base = static_cast<const NameExpr&>(member.base());
      if (base.name() == "self")
        return async_field(handle.location(), member.member());
      return std::make_unique<MemberAccessExpr>(
          handle.location(),
          std::make_unique<NameExpr>(handle.location(), base.name()),
          member.member());
    }
    return nullptr;
  };

  auto expand_combinator = [&](std::vector<StmtPtr>& out,
                               const SourceLocation& where,
                               const CallExpr& call,
                               ExprPtr value_target) {
    const bool is_select = call.callee() == "task.select";
    const std::string& name = call.callee();
    if (call.arguments().empty() || call.arguments().size() > 4) {
      diagnostics.error(diag::kAsyncUnsupported, where,
                        "'" + name +
                            "' takes between one and four task handles, found " +
                            std::to_string(call.arguments().size()));
      return;
    }
    for (const ExprPtr& argument : call.arguments()) {
      if (argument->kind() != Expr::Kind::Name &&
          argument->kind() != Expr::Kind::MemberAccess) {
        diagnostics.error(diag::kAsyncUnsupported, argument->location(),
                          "'" + name +
                              "' needs a named 'Task<T>' handle; bind the "
                              "launch to a local first");
        return;
      }
    }

    ++suspension;
    std::vector<ExprPtr> wait_args;
    bool handles_ok = true;
    for (const ExprPtr& argument : call.arguments()) {
      ExprPtr handle = clone_handle(*argument);
      if (handle == nullptr) {
        diagnostics.error(diag::kAsyncUnsupported, argument->location(),
                          "'" + name +
                              "' needs a handle that is a name or a field of "
                              "one");
        handles_ok = false;
        break;
      }
      wait_args.push_back(std::move(handle));
    }
    if (!handles_ok) return;

    auto suspend_block = std::make_unique<BlockStmt>(where);
    suspend_block->statements().push_back(std::make_unique<AssignmentStmt>(
        where, async_field(where, kAsyncStateField),
        std::make_unique<IntegerLiteralExpr>(where, suspension)));
    auto suspend_return = std::make_unique<ReturnStmt>(where, nullptr);
    suspend_return->set_suspends_machine(true);
    suspend_block->statements().push_back(std::move(suspend_return));
    out.push_back(std::make_unique<IfStmt>(
        where,
        std::make_unique<CallExpr>(
            where,
            is_select ? "task.__await_suspend_select"
                      : "task.__await_suspend_join",
            std::move(wait_args)),
        std::move(suspend_block), nullptr));
    out.push_back(std::make_unique<LabelStmt>(
        where, async_resume_label(suspension), nullptr));
    emit_cancel_guard(out, where, {}, nullptr, {});

    if (value_target == nullptr) {
      // `await task.join(...)` as a statement waits without taking the values.
      emit_cancel_guard(out, where, {}, nullptr, {});
      return;
    }

    if (is_select) {
      // The winner index lives in a machine field: a resumption on another
      // worker reads it back after the label.
      const std::string index_field =
          "__select_index_" + std::to_string(suspension);
      extra_fields.push_back(AsyncMachineField{
          index_field, Type::int_type(),
          std::make_unique<IntegerLiteralExpr>(where, 0)});
      out.push_back(std::make_unique<AssignmentStmt>(
          where, async_field(where, index_field),
          std::make_unique<CallExpr>(where, "task.__wait_index",
                                     std::vector<ExprPtr>{})));
      std::vector<ExprPtr> extract_args;
      for (const ExprPtr& argument : call.arguments())
        extract_args.push_back(clone_handle(*argument));
      extract_args.push_back(async_field(where, index_field));
      std::vector<ExprPtr> pair;
      pair.push_back(async_field(where, index_field));
      pair.push_back(std::make_unique<CallExpr>(
          where, "task.__await_extract_at", std::move(extract_args)));
      out.push_back(std::make_unique<AssignmentStmt>(
          where, std::move(value_target),
          std::make_unique<TupleLiteralExpr>(where, std::move(pair))));
    } else {
      std::vector<ExprPtr> elements;
      for (const ExprPtr& argument : call.arguments()) {
        std::vector<ExprPtr> extract_args;
        extract_args.push_back(clone_handle(*argument));
        elements.push_back(std::make_unique<CallExpr>(
            where, "task.__await_extract", std::move(extract_args)));
      }
      out.push_back(std::make_unique<AssignmentStmt>(
          where, std::move(value_target),
          std::make_unique<TupleLiteralExpr>(where, std::move(elements))));
    }
    emit_cancel_guard(out, where, {}, nullptr, {});
  };

  std::function<void(std::vector<StmtPtr>&, std::vector<StmtPtr>&, bool, bool)>
      rewrite_statements = [&](std::vector<StmtPtr>& in,
                               std::vector<StmtPtr>& out,
                               bool top_level,
                               bool allow_suspend) {
    for (StmtPtr& statement : in) {
      if (!statement) continue;
      if (statement->kind() == Stmt::Kind::VariableDeclaration) {
        auto& declaration = static_cast<VariableDeclarationStmt&>(*statement);
        const auto discovered = declared_fields.find(&declaration);
        if (discovered == declared_fields.end()) {
          // A binding the desugarer emitted itself (a stream item) stays local.
          out.push_back(std::move(statement));
          continue;
        }
        const std::string& field = discovered->second;
        if (allow_suspend && declaration.initializer().kind() == Expr::Kind::Await) {
          auto& awaited = static_cast<AwaitExpr&>(*declaration.initializer_ref());
          if (const CallExpr* combinator =
                  combinator_call(awaited.operand_ref())) {
            expand_combinator(out, awaited.location(), *combinator,
                              async_field(declaration.location(), field));
            continue;
          }
          ExprPtr awaited_operand = std::move(awaited.operand_ref());
          emit_await_suspension(
              out, awaited.location(), std::move(awaited_operand),
              async_field(declaration.location(), field),
              declaration.annotation());
          continue;
        }
        out.push_back(std::make_unique<AssignmentStmt>(
            declaration.location(), async_field(declaration.location(), field),
            std::move(declaration.initializer_ref())));
        continue;
      }
      if (statement->kind() == Stmt::Kind::Assignment) {
        auto& assignment = static_cast<AssignmentStmt&>(*statement);
        if (allow_suspend && assignment.value().kind() == Expr::Kind::Await) {
          auto& awaited = static_cast<AwaitExpr&>(*assignment.value_ref());
          Type expected = Type::error();
          if (assignment.target().kind() == Expr::Kind::MemberAccess) {
            const auto& mem = static_cast<const MemberAccessExpr&>(assignment.target());
            if (mem.base().kind() == Expr::Kind::Name &&
                static_cast<const NameExpr&>(mem.base()).name() == "self") {
              auto it = hoisted_types.find(mem.member());
              if (it != hoisted_types.end()) expected = it->second;
            }
          }
          if (const CallExpr* combinator =
                  combinator_call(awaited.operand_ref())) {
            expand_combinator(out, awaited.location(), *combinator,
                              std::move(assignment.target_ref()));
            continue;
          }
          ExprPtr awaited_operand = std::move(awaited.operand_ref());
          emit_await_suspension(out, awaited.location(),
                                std::move(awaited_operand),
                                std::move(assignment.target_ref()), expected);
          continue;
        }
        out.push_back(std::move(statement));
        continue;
      }
      if (statement->kind() == Stmt::Kind::Return) {
        auto& returned = static_cast<ReturnStmt&>(*statement);
        if (returned.has_value() && has_result) {
          // `return await expr;` suspends like any other await, and the value the
          // machine publishes is the one the awaited task produced.
          if (allow_suspend && returned.value()->kind() == Expr::Kind::Await) {
            auto& awaited = static_cast<AwaitExpr&>(*returned.value_ref());
            if (const CallExpr* combinator =
                    combinator_call(awaited.operand_ref())) {
              expand_combinator(out, awaited.location(), *combinator,
                                async_field(returned.location(), kAsyncResultField));
            } else {
              ExprPtr awaited_operand = std::move(awaited.operand_ref());
              emit_await_suspension(
                  out, awaited.location(), std::move(awaited_operand),
                  async_field(returned.location(), kAsyncResultField), result_type);
            }
          } else {
            out.push_back(std::make_unique<AssignmentStmt>(
                returned.location(),
                async_field(returned.location(), kAsyncResultField),
                std::move(returned.value_ref())));
          }
        }
        emit_release_task_fields(out, returned.location());
        out.push_back(async_finish_machine(returned.location()));
        out.push_back(std::make_unique<ReturnStmt>(returned.location(), nullptr));
        continue;
      }
      if (allow_suspend && statement->kind() == Stmt::Kind::Expression &&
          static_cast<const ExprStmt&>(*statement).expr().kind() == Expr::Kind::Await) {
        auto& expression_statement = static_cast<ExprStmt&>(*statement);
        auto& awaited = static_cast<AwaitExpr&>(*expression_statement.expr_ref());
        if (const CallExpr* combinator = combinator_call(awaited.operand_ref())) {
          expand_combinator(out, awaited.location(), *combinator, nullptr);
          continue;
        }
        ExprPtr awaited_operand = std::move(awaited.operand_ref());
              emit_await_suspension(out, awaited.location(),
                              std::move(awaited_operand), nullptr,
                              Type::void_type());
        continue;
      }
      if (statement->kind() == Stmt::Kind::Block) {
        auto& block = static_cast<BlockStmt&>(*statement);
        auto rewritten = std::make_unique<BlockStmt>(block.location());
        rewrite_statements(block.statements(), rewritten->statements(),
                           /*top_level=*/false, allow_suspend);
        out.push_back(std::move(rewritten));
        continue;
      }
      if (statement->kind() == Stmt::Kind::If) {
        auto& branch = static_cast<IfStmt&>(*statement);
        auto new_then = std::make_unique<BlockStmt>(branch.then_branch().location());
        rewrite_statements(branch.then_branch_ref()->statements(),
                           new_then->statements(), /*top_level=*/false,
                           allow_suspend);
        branch.then_branch_ref() = std::move(new_then);
        if (branch.has_else()) {
          std::vector<StmtPtr> single;
          single.push_back(std::move(branch.else_branch_ref()));
          std::vector<StmtPtr> rewritten_else;
          rewrite_statements(single, rewritten_else, /*top_level=*/false,
                             allow_suspend);
          if (!rewritten_else.empty())
            branch.else_branch_ref() = std::move(rewritten_else.front());
        }
        out.push_back(std::move(statement));
        continue;
      }
      if (statement->kind() == Stmt::Kind::While) {
        auto& loop = static_cast<WhileStmt&>(*statement);
        auto new_body = std::make_unique<BlockStmt>(loop.body().location());
        loop_timeouts.emplace_back();
        rewrite_statements(loop.body_ref()->statements(), new_body->statements(),
                           /*top_level=*/false, allow_suspend);
        loop.body_ref() = std::move(new_body);
        loop_timeouts.pop_back();
        out.push_back(std::move(statement));
        continue;
      }
      if (statement->kind() == Stmt::Kind::TaskScope) {
        auto& scope = static_cast<TaskScopeStmt&>(*statement);
        auto new_body = std::make_unique<BlockStmt>(scope.body().location());
        rewrite_statements(scope.body_ref()->statements(), new_body->statements(),
                           /*top_level=*/false, /*allow_suspend=*/false);
        scope.body_ref() = std::move(new_body);
        out.push_back(std::move(statement));
        continue;
      }
      if (statement->kind() == Stmt::Kind::StreamFor) {
        auto& loop = static_cast<StreamForStmt&>(*statement);
        const std::string state_field =
            "__stream_more_" + std::to_string(++stream_for_states);
        extra_fields.push_back(AsyncMachineField{
            state_field, Type::bool_type(),
            std::make_unique<BoolLiteralExpr>(where_of(loop), true)});
        // `self.__stream_more_N = true;`
        out.push_back(std::make_unique<AssignmentStmt>(
            loop.location(), async_field(loop.location(), state_field),
            std::make_unique<BoolLiteralExpr>(loop.location(), true)));
        // `while (self.__stream_more_N) { more = await stream.ready(s); ... }`
        auto body = std::make_unique<BlockStmt>(loop.location());
        // The binding rewriter has already run, so a hoisted stream name is read
        // back through its machine field.
        const auto stream_operand = [&]() -> ExprPtr {
          if (hoisted_types.count(loop.stream_name()) != 0)
            return async_field(loop.location(), loop.stream_name());
          return std::make_unique<NameExpr>(loop.location(), loop.stream_name());
        };
        std::vector<ExprPtr> ready_args;
        ready_args.push_back(stream_operand());
        emit_await_suspension(
            body->statements(), loop.location(),
            std::make_unique<CallExpr>(loop.location(), "stream.ready",
                                       std::move(ready_args)),
            async_field(loop.location(), state_field), Type::bool_type());
        auto guarded = std::make_unique<BlockStmt>(loop.location());
        std::vector<ExprPtr> take_args;
        take_args.push_back(stream_operand());
        guarded->statements().push_back(std::make_unique<VariableDeclarationStmt>(
            loop.item_location(), BindingKind::Let, loop.item_name(),
            /*has_annotation=*/false, Type::error(),
            std::make_unique<CallExpr>(loop.location(), "stream.take_value",
                                       std::move(take_args)),
            false));
        for (StmtPtr& child : loop.body_ref()->statements())
          guarded->statements().push_back(std::move(child));
        body->statements().push_back(std::make_unique<IfStmt>(
            loop.location(), async_field(loop.location(), state_field),
            std::move(guarded), nullptr));
        out.push_back(std::make_unique<WhileStmt>(
            loop.location(), async_field(loop.location(), state_field),
            std::move(body)));
        continue;
      }
      if (statement->kind() == Stmt::Kind::Timeout) {
        // The region handle is a machine field: a coroutine that suspends inside
        // the region may resume on any worker, so the handle must live in the
        // state machine rather than in a stack value.
        auto& region = static_cast<TimeoutStmt&>(*statement);
        const std::string handle_field =
            "__timeout_h_" + std::to_string(++timeout_regions);
        extra_fields.push_back(AsyncMachineField{
            handle_field, Type::pointer_type(Type::void_type()),
            std::make_unique<IntegerLiteralExpr>(
                region.location(), 0, std::string(), /*null_pointer=*/true)});
        timeout_fields.push_back(handle_field);
        std::vector<ExprPtr> enter_args;
        enter_args.push_back(std::move(region.duration_ref()));
        out.push_back(std::make_unique<AssignmentStmt>(
            region.location(), async_field(region.location(), handle_field),
            std::make_unique<CallExpr>(region.location(), "task.__timeout_enter",
                                       std::move(enter_args))));
        const bool in_loop = !loop_timeouts.empty();
        if (in_loop) loop_timeouts.back().push_back(handle_field);
        rewrite_statements(region.body_ref()->statements(), out,
                           /*top_level=*/false, allow_suspend);
        if (in_loop) loop_timeouts.back().pop_back();
        std::vector<ExprPtr> exit_args;
        exit_args.push_back(async_field(region.location(), handle_field));
        out.push_back(std::make_unique<ExprStmt>(
            region.location(),
            std::make_unique<CallExpr>(region.location(), "task.__timeout_exit",
                                       std::move(exit_args))));
        out.push_back(std::make_unique<AssignmentStmt>(
            region.location(), async_field(region.location(), handle_field),
            std::make_unique<IntegerLiteralExpr>(
                region.location(), 0, std::string(), /*null_pointer=*/true)));
        continue;
      }
      if (statement->kind() == Stmt::Kind::For) {
        auto& loop = static_cast<ForStmt&>(*statement);
        auto new_body = std::make_unique<BlockStmt>(loop.body().location());
        loop_timeouts.emplace_back();
        rewrite_statements(loop.body_ref()->statements(), new_body->statements(),
                           /*top_level=*/false, /*allow_suspend=*/false);
        loop.body_ref() = std::move(new_body);
        loop_timeouts.pop_back();
        out.push_back(std::move(statement));
        continue;
      }
      if (statement->kind() == Stmt::Kind::ForIn) {
        auto& loop = static_cast<ForInStmt&>(*statement);
        auto new_body = std::make_unique<BlockStmt>(loop.body().location());
        loop_timeouts.emplace_back();
        rewrite_statements(loop.body_ref()->statements(), new_body->statements(),
                           /*top_level=*/false, /*allow_suspend=*/false);
        loop_timeouts.pop_back();
        loop.body_ref() = std::move(new_body);
        out.push_back(std::move(statement));
        continue;
      }
      if (statement->kind() == Stmt::Kind::DoWhile) {
        auto& loop = static_cast<DoWhileStmt&>(*statement);
        auto new_body = std::make_unique<BlockStmt>(loop.body().location());
        loop_timeouts.emplace_back();
        rewrite_statements(loop.body_ref()->statements(), new_body->statements(),
                           /*top_level=*/false, allow_suspend);
        loop_timeouts.pop_back();
        loop.body_ref() = std::move(new_body);
        out.push_back(std::move(statement));
        continue;
      }
      if (statement->kind() == Stmt::Kind::Break ||
          statement->kind() == Stmt::Kind::Continue) {
        // Leaving the loop leaves every timed region opened inside it: close them
        // here, because the loop's own exit statement is not on this path.
        if (!loop_timeouts.empty()) {
          for (auto field = loop_timeouts.back().rbegin();
               field != loop_timeouts.back().rend(); ++field) {
            std::vector<ExprPtr> exit_args;
            exit_args.push_back(async_field(statement->location(), *field));
            out.push_back(std::make_unique<ExprStmt>(
                statement->location(),
                std::make_unique<CallExpr>(statement->location(),
                                           "task.__timeout_exit",
                                           std::move(exit_args))));
            out.push_back(std::make_unique<AssignmentStmt>(
                statement->location(), async_field(statement->location(), *field),
                std::make_unique<IntegerLiteralExpr>(statement->location(), 0,
                                                     std::string(),
                                                     /*null_pointer=*/true)));
          }
        }
        out.push_back(std::move(statement));
        continue;
      }
      out.push_back(std::move(statement));
    }
  };

  const bool ends_with_return =
      !statements.empty() && statements.back()->kind() == Stmt::Kind::Return;

  auto rewritten_body_stmts = std::vector<StmtPtr>{};
  binding_rewriter.rewrite_block(function.body_ref());
  rewrite_statements(statements, rewritten_body_stmts,
                     /*top_level=*/true, /*allow_suspend=*/true);
  if (!ends_with_return) {
    emit_release_task_fields(rewritten_body_stmts, location);
    rewritten_body_stmts.push_back(async_finish_machine(location));
  }
  statements.clear();

  auto resume_body = std::make_unique<BlockStmt>(location);
  if (suspension > 0) {
    std::vector<SwitchCase> arms;
    for (long long idx = 1; idx <= suspension; ++idx) {
      SwitchCase arm;
      auto resume_label = std::make_unique<IntegerLiteralExpr>(location, idx);
      arm.pattern_location = location;
      auto resume_pattern = std::make_unique<Pattern>(PatternKind::Literal, location);
      resume_pattern->literal_kind = PatternLiteralKind::Integer;
      resume_pattern->int_value = idx;
      resume_pattern->literal_expr = std::move(resume_label);
      arm.pattern = std::move(resume_pattern);
      arm.body = std::make_unique<BlockStmt>(location);
      arm.body->statements().push_back(std::make_unique<GotoStmt>(
          location, async_resume_label(idx)));
      arms.push_back(std::move(arm));
    }
    SwitchCase fallthrough;
    fallthrough.is_default = true;
    fallthrough.body = std::make_unique<BlockStmt>(location);
    arms.push_back(std::move(fallthrough));
    resume_body->statements().push_back(std::make_unique<SwitchStmt>(
        location, async_field(location, kAsyncStateField), std::move(arms)));
  }
  for (StmtPtr& st : rewritten_body_stmts) {
    resume_body->statements().push_back(std::move(st));
  }

  const std::string machine_name = async_state_machine_name(function.name());

  std::vector<Parameter> machine_fields;
  machine_fields.push_back(Parameter{kAsyncStateField, Type::int_type(), location});
  std::vector<std::pair<std::string, ExprPtr>> construction;
  construction.emplace_back(kAsyncStateField,
                            std::make_unique<IntegerLiteralExpr>(location, 0));
  for (AsyncMachineField& field : fields) {
    machine_fields.push_back(Parameter{field.name, field.type, location,
                                       field.borrowed, field.mutable_borrow});
    construction.emplace_back(field.name, std::move(field.initial));
  }
  for (AsyncMachineField& field : extra_fields) {
    machine_fields.push_back(Parameter{field.name, field.type, location});
    construction.emplace_back(field.name, std::move(field.initial));
  }
  if (has_result) {
    machine_fields.push_back(Parameter{kAsyncResultField, result_type, location});
    construction.emplace_back(kAsyncResultField,
                              async_zero_value(result_type, location));
  }

  std::vector<std::unique_ptr<FunctionDecl>> methods;
  methods.push_back(std::make_unique<FunctionDecl>(
      Type::void_type(), "resume", std::vector<Parameter>{}, std::move(resume_body),
      location));
  auto machine = std::make_unique<ClassDecl>(machine_name, std::move(machine_fields),
                                             std::move(methods), location);
  // The method is flattened exactly as a declared one is: `resume` becomes
  // `AsyncState_<function>_resume(&machine)`.
  desugar_class_methods(*machine, program);

  // Generate the scheduler step adapter `__nrq_async_step_<name>(self)` that
  // drives `self.resume()`, publishes the completion result, and returns the
  // runtime step status code (`COMPLETED`, `SUSPENDED`, `YIELDED`, `FAILED`,
  // or `CANCELLED`).
  const std::string step_name = "__nrq_async_step_" + function.name();
  auto step_body = std::make_unique<BlockStmt>(location);
  step_body->statements().push_back(std::make_unique<ExprStmt>(
      location,
      std::make_unique<CallExpr>(location,
                                 std::make_unique<NameExpr>(location, "self"),
                                 "resume", std::vector<ExprPtr>{})));
  step_body->statements().push_back(std::make_unique<VariableDeclarationStmt>(
      location, BindingKind::Let, "__nrq_step_st", /*has_annotation=*/true,
      Type::int_type(),
      std::make_unique<CallExpr>(location, "task.__poll_step_status",
                                 std::vector<ExprPtr>{}),
      false));
  {
    auto err_block = std::make_unique<BlockStmt>(location);
    err_block->statements().push_back(std::make_unique<ReturnStmt>(
        location, std::make_unique<NameExpr>(location, "__nrq_step_st")));
    step_body->statements().push_back(std::make_unique<IfStmt>(
        location,
        std::make_unique<BinaryExpr>(
            location, BinaryOp::Less,
            std::make_unique<NameExpr>(location, "__nrq_step_st"),
            std::make_unique<IntegerLiteralExpr>(location, 0)),
        std::move(err_block), nullptr));
  }
  {
    auto done_block = std::make_unique<BlockStmt>(location);
    if (has_result) {
      std::vector<ExprPtr> set_args;
      set_args.push_back(async_field(location, kAsyncResultField));
      done_block->statements().push_back(std::make_unique<ExprStmt>(
          location, std::make_unique<CallExpr>(location, "task.__set_result",
                                               std::move(set_args))));
    }
    done_block->statements().push_back(std::make_unique<ReturnStmt>(
        location, std::make_unique<IntegerLiteralExpr>(location, 0)));
    step_body->statements().push_back(std::make_unique<IfStmt>(
        location,
        std::make_unique<BinaryExpr>(
            location, BinaryOp::Equal, async_field(location, kAsyncStateField),
            std::make_unique<IntegerLiteralExpr>(location, kAsyncFinished)),
        std::move(done_block), nullptr));
  }
  step_body->statements().push_back(std::make_unique<ReturnStmt>(
      location, std::make_unique<NameExpr>(location, "__nrq_step_st")));

  Parameter step_self;
  step_self.name = "self";
  step_self.type = Type::pointer_type(Type::struct_type(machine_name));
  step_self.location = location;
  step_self.borrowed = true;
  step_self.mutable_borrow = true;
  auto step_fn = std::make_unique<FunctionDecl>(
      Type::int_type(), step_name, std::vector<Parameter>{step_self},
      std::move(step_body), location);
  program.functions().push_back(std::move(step_fn));

  // The frame's teardown. The hoisted parameters and locals are the machine's
  // fields, so a CDMM walk over each owning one releases what the frame holds
  // when the task is destroyed - after it finished or while it was still
  // suspended and got cancelled. The result is deliberately not walked: it was
  // handed to the awaiting side, or copied into the runtime's result box, so the
  // frame no longer owns it. A null-initialized field frees nothing.
  std::function<bool(const Type&)> owning_value =
      [&](const Type& type) -> bool {
    if (!type.is_valid()) return false;
    if (type.is_owned_string() || type.is_owned_array() ||
        type.is_dynamic_array() || type.is_soa() || type.is_owned_pointer() ||
        type.is_adt() || (type.is_struct() && type.has_type_arguments()))
      return true;
    if (type.is_tuple()) {
      for (const Type& element : type.tuple_elements())
        if (owning_value(element)) return true;
      return false;
    }
    if (type.is_struct() && !type.has_type_arguments())
      for (const std::pair<std::string, Type>& field : type.struct_fields())
        if (owning_value(field.second)) return true;
    return false;
  };
  std::string drop_name;
  auto drop_body = std::make_unique<BlockStmt>(location);
  // The fields are released in reverse declaration order, like a scope's own
  // bindings: the owner a release ends can itself be the borrow the next read
  // walks through, so only what no later release reads may go first.
  for (auto field_it = fields.rbegin(); field_it != fields.rend(); ++field_it) {
    const AsyncMachineField& field = *field_it;
    if (!owning_value(field.type)) continue;
    // A text buffer has its own release; every other owning shape is walked by
    // the CDMM field teardown, which recurses into a tuple or a payload.
    const std::string callee = field.type.is_owned_string()
                                   ? "file.free_text"
                                   : "aggregate.owned_drop";
    std::vector<ExprPtr> drop_args;
    drop_args.push_back(async_field(location, field.name));
    drop_body->statements().push_back(std::make_unique<ExprStmt>(
        location,
        std::make_unique<CallExpr>(location, callee, std::move(drop_args))));
  }
  if (!drop_body->statements().empty()) {
    drop_name = "__nrq_async_drop_" + function.name();
    Parameter drop_self;
    drop_self.name = "self";
    drop_self.type = Type::pointer_type(Type::struct_type(machine_name));
    drop_self.location = location;
    drop_self.borrowed = true;
    drop_self.mutable_borrow = true;
    program.functions().push_back(std::make_unique<FunctionDecl>(
        Type::void_type(), drop_name, std::vector<Parameter>{drop_self},
        std::move(drop_body), location));
  }
  program.async_links().push_back(Program::AsyncLink{
      function.name(), machine_name, step_name, drop_name, result_type});

  // The declared function becomes the machine's constructor. Returning the
  // aggregate by value is a move, so the caller owns the state it drives.
  body.statements().push_back(std::make_unique<VariableDeclarationStmt>(
      location, BindingKind::Var, "machine", /*has_annotation=*/true,
      Type::struct_type(machine_name),
      std::make_unique<StructInitExpr>(location, machine_name, std::move(construction)),
      false));
  body.statements().push_back(std::make_unique<ReturnStmt>(
      location, std::make_unique<NameExpr>(location, "machine")));
  function.set_return_type(Type::struct_type(machine_name));
  // What is left is an ordinary factory; nothing may lower it as a coroutine.
  function.set_async(false);

  program.classes().push_back(std::move(machine));
}

void desugar_async_functions(Program& program, DiagnosticEngine& diagnostics) {
  // The transform appends functions (the resumption methods) and classes (the
  // machines) as it goes, so the declared functions are visited by index over the
  // count taken here, and each pointee stays valid as the vector grows.
  const std::size_t declared = program.functions().size();
  for (std::size_t index = 0; index < declared; ++index) {
    FunctionDecl& function = *program.functions()[index];
    if (!function.is_async()) continue;
    desugar_async_function(function, program, diagnostics);
  }
}

}  // namespace

namespace {

// A triple component such as the vendor or environment is matched exactly.
// The spelling is checked so a typo like `environment("MSVC")` is a clear
// predicate error instead of a predicate that is silently false.
bool is_cfg_triple_component(string_view value) {
  if (value.empty()) return false;
  for (const char ch : value) {
    const bool lower = ch >= 'a' && ch <= 'z';
    const bool digit = ch >= '0' && ch <= '9';
    if (!lower && !digit && ch != '_' && ch != '-') return false;
  }
  return true;
}

string cfg_arm_description(const SourceLocation& location,
                           const string& predicate) {
  string text;
  if (!predicate.empty())
    text = predicate + " at line " + to_string(location.line);
  else
    text = "the unconditional declaration at line " + to_string(location.line);
  return text;
}

}  // namespace

bool Parser::evaluate_cfg_pointer_bits(const Token& name_tok,
                                       const Token& arg_tok) {
  const long long bits = arg_tok.integer_value;
  if (bits != 32 && bits != 64) {
    error_at(arg_tok, diag::kInvalidCfgPredicate,
             "invalid pointer width " + to_string(bits) +
                 " in '@cfg(pointer_bits(...))'; expected 32 or 64");
    return false;
  }
  (void)name_tok;
  return target_platform_.pointer_bits == bits;
}

bool Parser::evaluate_cfg_atom(const Token& name_tok, const Token& arg_tok) {
  const string& name = name_tok.text;
  const string& value = arg_tok.string_value;
  if (name == "capability") {
    if (!is_known_capability(value)) {
      const string message = "unknown capability '" + value +
                             "'; known capabilities: " +
                             capability_catalog_text();
      error_at(arg_tok, diag::kUnknownCfgCapability, message);
      return false;
    }
    return target_platform_.has_capability(value);
  }
  if (name == "config") {
    string symbol_error;
    if (!parse_cfg_symbol_name(value, symbol_error)) {
      error_at(arg_tok, diag::kInvalidCfgPredicate, symbol_error);
      return false;
    }
    return target_platform_.has_cfg_symbol(value);
  }
  if (name == "os" || name == "host_os") {
    TargetOs parsed = TargetOs::Unknown;
    if (!parse_target_os_name(value, parsed)) {
      error_at(arg_tok, diag::kInvalidCfgPredicate,
               "unknown operating system '" + value +
                   "'; expected windows, linux, macos, freebsd or other");
      return false;
    }
    return (name == "os" ? target_platform_.os : target_platform_.host_os) ==
           parsed;
  }
  if (name == "arch" || name == "host_arch") {
    TargetArch parsed = TargetArch::Unknown;
    if (!parse_target_arch_name(value, parsed)) {
      error_at(arg_tok, diag::kInvalidCfgPredicate,
               "unknown architecture '" + value +
                   "'; expected x86_64, aarch64, x86, arm, riscv64 or other");
      return false;
    }
    return (name == "arch" ? target_platform_.arch
                           : target_platform_.host_arch) == parsed;
  }
  if (name == "abi" || name == "host_abi") {
    TargetAbi parsed = TargetAbi::Unknown;
    if (!parse_target_abi_name(value, parsed)) {
      error_at(arg_tok, diag::kInvalidCfgPredicate,
               "unknown ABI '" + value +
                   "'; expected msvc, gnu, musl, android, macos or other");
      return false;
    }
    return (name == "abi" ? target_platform_.abi
                          : target_platform_.host_abi) == parsed;
  }
  if (name == "endian") {
    TargetEndian parsed = TargetEndian::Little;
    if (!parse_target_endian_name(value, parsed)) {
      error_at(arg_tok, diag::kInvalidCfgPredicate,
               "unknown byte order '" + value + "'; expected little or big");
      return false;
    }
    return target_platform_.endian == parsed;
  }
  if (name == "vendor") {
    if (!is_cfg_triple_component(value)) {
      error_at(arg_tok, diag::kInvalidCfgPredicate,
               "invalid target vendor '" + value +
                   "'; expected a lowercase triple vendor name such as pc or "
                   "apple");
      return false;
    }
    return target_platform_.vendor == value;
  }
  if (name == "environment") {
    if (!is_cfg_triple_component(value)) {
      error_at(arg_tok, diag::kInvalidCfgPredicate,
               "invalid target environment '" + value +
                   "'; expected a lowercase triple environment name such as "
                   "msvc, gnu, musl or android");
      return false;
    }
    return target_platform_.environment == value;
  }
  if (name == "triple") {
    if (value.empty()) {
      error_at(arg_tok, diag::kInvalidCfgPredicate,
               "empty target triple in '@cfg(triple(...))'; expected a full "
               "triple such as x86_64-pc-windows-msvc");
      return false;
    }
    return target_platform_.triple == value;
  }
  error_at(name_tok, diag::kInvalidCfgPredicate,
           "unknown '@cfg' predicate '" + name +
               "'; expected os, arch, abi, endian, capability, config, "
               "vendor, environment, pointer_bits, host_os, host_arch, "
               "host_abi, triple, all, any or not");
  return false;
}

bool Parser::parse_cfg_predicate() {
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kInvalidCfgPredicate,
             "expected a '@cfg(...)' predicate, found " +
                 string(describe_token(peek())));
    if (!check(TokenKind::EndOfFile) && !check(TokenKind::RParen)) advance();
    return false;
  }
  const Token name = advance();
  if (name.text == "all" || name.text == "any" || name.text == "not") {
    if (!match(TokenKind::LParen)) {
      error_at(peek(), diag::kInvalidCfgPredicate,
               "expected '(' after '" + name.text + "' in '@cfg(...)'");
      return false;
    }
    vector<bool> values;
    if (check(TokenKind::RParen)) {
      error_at(peek(), diag::kInvalidCfgPredicate,
               "'" + name.text +
                   "' in '@cfg(...)' requires at least one predicate");
    } else {
      while (true) {
        values.push_back(parse_cfg_predicate());
        if (!match(TokenKind::Comma)) break;
        if (check(TokenKind::RParen) || check(TokenKind::EndOfFile)) {
          error_at(peek(), diag::kInvalidCfgPredicate,
                   "expected a predicate after ',' in '@cfg(" + name.text +
                       "(...))'");
          break;
        }
      }
    }
    if (!match(TokenKind::RParen)) {
      error_at(peek(), diag::kInvalidCfgPredicate,
               "expected ')' after '" + name.text +
                   "' predicates in '@cfg(...)'");
      while (!check(TokenKind::RParen) && !check(TokenKind::EndOfFile))
        advance();
      match(TokenKind::RParen);
    }
    if (name.text == "not") {
      if (values.size() > 1) {
        error_at(name, diag::kInvalidCfgPredicate,
                 "'not' in '@cfg(...)' takes exactly one predicate");
      }
      return values.size() == 1 ? !values.front() : false;
    }
    if (name.text == "all") {
      bool result = true;
      for (const bool value : values) result = result && value;
      return result;
    }
    bool result = false;
    for (const bool value : values) result = result || value;
    return result;
  }
  const bool known_atom =
      name.text == "os" || name.text == "arch" || name.text == "abi" ||
      name.text == "endian" || name.text == "capability" ||
      name.text == "config" || name.text == "vendor" ||
      name.text == "environment" || name.text == "pointer_bits" ||
      name.text == "host_os" || name.text == "host_arch" ||
      name.text == "host_abi" || name.text == "triple";
  if (!known_atom && !check(TokenKind::LParen)) {
    error_at(name, diag::kInvalidCfgPredicate,
             "unknown '@cfg' predicate '" + name.text +
                 "'; expected os, arch, abi, endian, capability, config, "
                 "vendor, environment, pointer_bits, host_os, host_arch, "
                 "host_abi, triple, all, any or not");
    return false;
  }
  if (!match(TokenKind::LParen)) {
    error_at(peek(), diag::kInvalidCfgPredicate,
             "expected '(' after '@cfg' predicate '" + name.text + "'");
    return false;
  }
  if (name.text == "pointer_bits") {
    // Pointer width is a number, so this predicate takes an integer literal
    // and rejects a string spelling with a precise message.
    if (!check(TokenKind::IntegerLiteral)) {
      error_at(peek(), diag::kInvalidCfgPredicate,
               "expected an integer literal argument (32 or 64) to '@cfg' "
               "predicate 'pointer_bits'");
      while (!check(TokenKind::RParen) && !check(TokenKind::EndOfFile)) advance();
      match(TokenKind::RParen);
      return false;
    }
    const Token argument = advance();
    if (!match(TokenKind::RParen)) {
      error_at(peek(), diag::kInvalidCfgPredicate,
               "expected ')' after the '@cfg' predicate argument");
    }
    return evaluate_cfg_pointer_bits(name, argument);
  }
  if (!check(TokenKind::StringLiteral)) {
    error_at(peek(), diag::kInvalidCfgPredicate,
             "expected a string literal argument to '@cfg' predicate '" +
                 name.text + "'");
    while (!check(TokenKind::RParen) && !check(TokenKind::EndOfFile)) advance();
    match(TokenKind::RParen);
    return false;
  }
  const Token argument = advance();
  if (!match(TokenKind::RParen)) {
    error_at(peek(), diag::kInvalidCfgPredicate,
             "expected ')' after the '@cfg' predicate argument");
  }
  return evaluate_cfg_atom(name, argument);
}

bool Parser::parse_cfg_annotation(std::string* rendered) {
  // The caller consumed '@'; position_ currently names the 'cfg' token.
  const size_t annotation_start = position_ >= 1 ? position_ - 1 : 0;
  advance();  // 'cfg'
  // Caller checked for '('; consume it here for symmetry with the predicate.
  if (!match(TokenKind::LParen)) {
    error_at(peek(), diag::kInvalidCfgPredicate,
             "expected '(' after '@cfg'");
    return false;
  }
  const bool result = parse_cfg_predicate();
  if (!match(TokenKind::RParen)) {
    error_at(peek(), diag::kInvalidCfgPredicate,
             "expected ')' to close '@cfg(...)'");
    while (!check(TokenKind::RParen) && !check(TokenKind::EndOfFile)) advance();
    match(TokenKind::RParen);
  }
  if (rendered != nullptr) {
    string text;
    for (size_t index = annotation_start; index < position_ &&
                                          index < tokens_.size(); ++index) {
      text += tokens_[index].text;
    }
    *rendered = text;
  }
  return result;
}

// Identity of a callable for `@cfg` conflict detection. Overloads of one name
// are different declarations: two generic templates with different parameter
// shapes or `where` bounds may coexist. Only declarations with the same shape
// conflict when two active `@cfg` arms declare them.
static string function_cfg_key(const FunctionDecl& function) {
  string key = function.name();
  if (function.is_generic()) {
    key += "<";
    for (const string& parameter : function.type_parameters())
      key += parameter + ",";
    for (const GenericValueParameter& parameter : function.value_parameters())
      key += "const " + parameter.name + ",";
    key += ">";
  }
  for (const TypeBound& bound : function.bounds()) {
    key += " where " + bound.type_parameter + ":" + bound.trait_name;
    for (const Type& argument : bound.interface_arguments)
      key += "," + argument.to_string();
    for (const auto& binding : bound.associated_bindings)
      key += "," + binding.first + "=" + binding.second.to_string();
  }
  key += "(";
  for (const Parameter& parameter : function.parameters()) {
    if (parameter.borrowed) key += parameter.mutable_borrow ? "&mut " : "&";
    if (parameter.shared) key += "shared ";
    if (parameter.out) key += "out ";
    key += parameter.type.to_string() + ",";
  }
  key += ")";
  if (function.is_static()) key += " static";
  return key;
}

bool Parser::report_cfg_conflict_in(
    unordered_map<string, CfgDeclarationRecord>& table, const char* kind,
    const string& name, const SourceLocation& location, bool cfg_guarded,
    const string& predicate, const string& display_name) {
  const string display = display_name.empty() ? name : display_name;
  const auto found = table.find(name);
  if (found == table.end()) {
    table.emplace(name, CfgDeclarationRecord{kind, display, location, predicate,
                                             cfg_guarded});
    return false;
  }
  const CfgDeclarationRecord& existing = found->second;
  // Two unconditional declarations keep the existing duplicate diagnostics:
  // this check exists only to explain conflicting `@cfg` implementations.
  if (!existing.cfg_guarded && !cfg_guarded) return false;
  const string message =
      string("conflicting ") + (string(cfg_guarded || existing.cfg_guarded
                                           ? "@cfg "
                                           : "") +
                                 kind + " declarations for '" + existing.display_name +
                                 "': " +
                                 cfg_arm_description(existing.location,
                                                     existing.predicate) +
                                 " and " +
                                 cfg_arm_description(location, predicate) +
                                 " are both active for target '" +
                                 target_platform_.triple + "'");
  diagnostics_.error(diag::kConflictingCfgDeclaration, location, message);
  return true;
}

bool Parser::report_cfg_conflict(Program& program, const char* kind,
                                 const string& name,
                                 const SourceLocation& location,
                                 bool cfg_guarded, const string& predicate,
                                 const string& display_name) {
  (void)program;
  const string kind_text(kind);
  const bool function_like =
      kind_text == "function" || kind_text == "method" ||
      kind_text == "comptime function" || kind_text == "extern function";
  if (kind_text == "const")
    return report_cfg_conflict_in(active_cfg_consts_, kind, name, location,
                                  cfg_guarded, predicate, display_name);
  auto& table = function_like ? active_cfg_functions_ : active_cfg_types_;
  return report_cfg_conflict_in(table, kind, name, location, cfg_guarded,
                                predicate, display_name);
}

void Parser::record_excluded_declaration(Program& program, const char* kind,
                                         const string& name,
                                         const SourceLocation& location,
                                         const string& predicate) {
  program.excluded_decls().push_back(Program::ExcludedDecl{
      kind, name, predicate, location});
}

unique_ptr<Program> Parser::parse_program() {
  auto program = make_unique<Program>();
  active_cfg_types_.clear();
  active_cfg_functions_.clear();
  active_cfg_consts_.clear();
  // `module` must open the file and every `import` must precede the first
  // declaration; both rules keep a module's dependency list readable at a
  // glance instead of scattering it through the file.
  bool seen_declaration = false;
  bool seen_import = false;
  while (!check(TokenKind::EndOfFile)) {
    // NVE Phase 8.3: '@capability(...)' declares the source file's authority
    // ceiling. It is accepted before the module declaration, imports and the
    // first declaration, and rejected once declarations have begun.
    if (check(TokenKind::At) && peek(1).kind == TokenKind::Identifier &&
        peek(1).text == "capability" && peek(2).kind == TokenKind::LParen) {
      vector<string> module_capabilities;
      SourceLocation module_capability_location;
      const bool parsed = parse_capability_name_annotation(
          "capability", module_capabilities, module_capability_location);
      if (seen_declaration) {
        error_at(peek(), diag::kUnexpectedToken,
                 "'@capability(...)' must appear before the first declaration");
      } else if (parsed) {
        program->add_capability_ceiling(module_capabilities,
                                        module_capability_location);
      }
      continue;
    }
    Visibility vis = Visibility::Public;
    bool repr_c = false;
    bool cfg_active = true;
    bool cfg_guarded = false;
    string cfg_predicates;
    vector<string> requires_names;
    bool has_requires_annotation = false;
    SourceLocation requires_location;
    vector<ResourceBudgetAnnotation> resource_budgets;
    DeadlineAnnotation deadline_annotation;
    bool has_deadline_annotation = false;
    vector<LockOrderAnnotation> lock_orders;
    bool concurrency_annotation = false;
    SourceLocation concurrency_location;
    bool terminates_annotation = false;
    SourceLocation terminates_location;
    bool constant_time_annotation = false;
    SourceLocation constant_time_location;
    vector<LivenessAnnotation> liveness_annotations;
    auto has_resource_annotation = [&]() {
      return !resource_budgets.empty() || has_deadline_annotation ||
             !lock_orders.empty();
    };
    auto has_advanced_annotation = [&]() {
      return concurrency_annotation || terminates_annotation ||
             constant_time_annotation || !liveness_annotations.empty();
    };
    auto apply_requires = [&](FunctionDecl& function) {
      if (has_requires_annotation) {
        function.set_requires_capabilities(requires_names, requires_location);
      }
    };
    auto apply_resources_to_function = [&](FunctionDecl& function) {
      for (ResourceBudgetAnnotation& budget : resource_budgets) {
        function.add_resource_budget(std::move(budget));
      }
      resource_budgets.clear();
      if (has_deadline_annotation) {
        function.set_deadline_annotation(deadline_annotation);
        has_deadline_annotation = false;
      }
      for (LockOrderAnnotation& order : lock_orders) {
        function.add_lock_order(std::move(order));
      }
      lock_orders.clear();
    };
    auto apply_resources_to_program = [&]() {
      for (ResourceBudgetAnnotation& budget : resource_budgets) {
        program->add_resource_budget(std::move(budget));
      }
      resource_budgets.clear();
      if (has_deadline_annotation) {
        program->set_deadline_annotation(deadline_annotation);
        has_deadline_annotation = false;
      }
      for (LockOrderAnnotation& order : lock_orders) {
        program->add_lock_order(std::move(order));
      }
      lock_orders.clear();
    };
    auto apply_advanced_to_function = [&](FunctionDecl& function) {
      if (concurrency_annotation) {
        function.set_concurrency_annotation(concurrency_location);
        concurrency_annotation = false;
      }
      if (terminates_annotation) {
        function.set_terminates_annotation(terminates_location);
        terminates_annotation = false;
      }
      if (constant_time_annotation) {
        function.set_constant_time_annotation(constant_time_location);
        constant_time_annotation = false;
      }
      for (LivenessAnnotation& liveness : liveness_annotations) {
        function.add_liveness_annotation(std::move(liveness));
      }
      liveness_annotations.clear();
    };
    auto apply_advanced_to_program = [&]() {
      if (concurrency_annotation) {
        program->set_concurrency_annotation(concurrency_location);
        concurrency_annotation = false;
      }
      if (terminates_annotation) {
        program->set_terminates_annotation(terminates_location);
        terminates_annotation = false;
      }
      if (constant_time_annotation) {
        program->set_constant_time_annotation(constant_time_location);
        constant_time_annotation = false;
      }
    };
    auto handle_module_advanced = [&](bool after_declaration) {
      if (!has_advanced_annotation()) return;
      if (!liveness_annotations.empty()) {
        error_at(peek(), diag::kExpectedToken,
                 "'@liveness(...)' applies only to functions");
        liveness_annotations.clear();
      }
      if (concurrency_annotation || terminates_annotation ||
          constant_time_annotation) {
        if (after_declaration) {
          error_at(peek(), diag::kUnexpectedToken,
                   "module-level advanced guarantee annotations must appear "
                   "before the first declaration");
          concurrency_annotation = false;
          terminates_annotation = false;
          constant_time_annotation = false;
        } else {
          apply_advanced_to_program();
        }
      }
    };
    auto reject_advanced_outside_function = [&]() {
      if (has_advanced_annotation()) {
        error_at(peek(), diag::kExpectedToken,
                 "expected a function declaration after advanced guarantee annotation");
        concurrency_annotation = false;
        terminates_annotation = false;
        constant_time_annotation = false;
        liveness_annotations.clear();
      }
    };
    auto reject_requires_outside_function = [&]() {
      if (has_requires_annotation) {
        error_at(peek(), diag::kExpectedToken,
                 "expected a function declaration after '@requires(...)'");
      }
    };
    auto reject_resources_outside_function = [&]() {
      if (has_resource_annotation()) {
        error_at(peek(), diag::kExpectedToken,
                 "expected a function declaration after resource annotation");
      }
    };
    // Visibility and annotations (`@cfg`, `@repr(C)`, `@requires`, `@budget`,
    // `@deadline`, `@lock_order`) may appear in any order before a module,
    // import or declaration. Every `@cfg` is parsed and evaluated even after
    // an earlier one failed, so all predicates are validated.
    while (true) {
      if (check(TokenKind::KwPublic) || check(TokenKind::KwPrivate)) {
        vis = match(TokenKind::KwPrivate) ? Visibility::Private
                                          : Visibility::Public;
        if (vis == Visibility::Public) advance();
        continue;
      }
      if (check(TokenKind::At)) {
        if (peek(1).kind == TokenKind::Identifier && peek(1).text == "cfg" &&
            peek(2).kind == TokenKind::LParen) {
          advance();  // '@'
          string rendered;
          const bool active = parse_cfg_annotation(&rendered);
          cfg_guarded = true;
          if (!active) cfg_active = false;
          if (!cfg_predicates.empty()) cfg_predicates += " ";
          cfg_predicates += rendered;
          continue;
        }
        if (peek(1).kind == TokenKind::Identifier && peek(1).text == "requires" &&
            peek(2).kind == TokenKind::LParen) {
          advance();  // '@'
          vector<string> names;
          SourceLocation location;
          parse_capability_name_annotation("requires", names, location);
          has_requires_annotation = true;
          if (!requires_location.is_valid()) requires_location = location;
          for (const string& name : names) {
            if (std::find(requires_names.begin(), requires_names.end(), name) ==
                requires_names.end()) {
              requires_names.push_back(name);
            }
          }
          continue;
        }
        if (peek(1).kind == TokenKind::Identifier && peek(1).text == "budget" &&
            peek(2).kind == TokenKind::LParen) {
          ResourceBudgetAnnotation budget;
          if (parse_budget_annotation(budget)) {
            resource_budgets.push_back(std::move(budget));
          }
          continue;
        }
        if (peek(1).kind == TokenKind::Identifier && peek(1).text == "deadline" &&
            peek(2).kind == TokenKind::LParen) {
          DeadlineAnnotation deadline;
          if (parse_deadline_annotation(deadline)) {
            deadline_annotation = std::move(deadline);
            has_deadline_annotation = true;
          }
          continue;
        }
        if (peek(1).kind == TokenKind::Identifier &&
            peek(1).text == "lock_order" &&
            peek(2).kind == TokenKind::LParen) {
          LockOrderAnnotation order;
          if (parse_lock_order_annotation(order)) {
            lock_orders.push_back(std::move(order));
          }
          continue;
        }
        if (peek(1).kind == TokenKind::Identifier &&
            peek(1).text == "concurrency") {
          SourceLocation location;
          if (parse_flag_annotation("concurrency", location)) {
            concurrency_annotation = true;
            concurrency_location = location;
          }
          continue;
        }
        if (peek(1).kind == TokenKind::Identifier &&
            peek(1).text == "terminates") {
          SourceLocation location;
          if (parse_flag_annotation("terminates", location)) {
            terminates_annotation = true;
            terminates_location = location;
          }
          continue;
        }
        if (peek(1).kind == TokenKind::Identifier &&
            peek(1).text == "constant_time") {
          SourceLocation location;
          if (parse_flag_annotation("constant_time", location)) {
            constant_time_annotation = true;
            constant_time_location = location;
          }
          continue;
        }
        if (peek(1).kind == TokenKind::Identifier &&
            peek(1).text == "liveness") {
          LivenessAnnotation liveness;
          if (parse_liveness_annotation(liveness)) {
            liveness_annotations.push_back(std::move(liveness));
          }
          continue;
        }
        if (peek(1).kind == TokenKind::Identifier &&
            peek(1).text == "capability" &&
            peek(2).kind == TokenKind::LParen) {
          if (has_resource_annotation()) {
            apply_resources_to_program();
          }
          vector<string> module_capabilities;
          SourceLocation module_capability_location;
          const bool parsed = parse_capability_name_annotation(
              "capability", module_capabilities, module_capability_location);
          if (seen_declaration) {
            error_at(
                peek(), diag::kUnexpectedToken,
                "'@capability(...)' must appear before the first declaration");
          } else if (parsed) {
            program->add_capability_ceiling(module_capabilities,
                                            module_capability_location);
          }
          continue;
        }
        advance();  // '@'
        if (check(TokenKind::Identifier) && peek().text == "repr" &&
            peek(1).kind == TokenKind::LParen) {
          advance();  // 'repr'
          advance();  // '('
          if (check(TokenKind::Identifier) && peek().text == "C") {
            advance();
            expect(TokenKind::RParen, "after '@repr(C'");
            repr_c = true;
          } else {
            error_at(peek(), diag::kExpectedToken,
                     "expected 'C' in '@repr(C)', the only layout annotation");
            advance();
          }
          continue;
        }
        error_at(peek(), diag::kExpectedToken,
                 "expected 'repr(C)', 'cfg(...)', 'requires(...)', "
                 "'budget(...)', 'deadline(...)', 'lock_order(...)', "
                 "'concurrency', 'terminates', 'liveness(...)' or "
                 "'constant_time' after '@'");
        continue;
      }
      break;
    }

    if (check(TokenKind::KwModule)) {
      reject_requires_outside_function();
      handle_module_advanced(seen_declaration || seen_import);
      if (has_resource_annotation()) {
        if (seen_declaration || seen_import) {
          error_at(peek(), diag::kUnexpectedToken,
                   "module-level resource annotations must appear before the "
                   "first declaration");
        } else {
          apply_resources_to_program();
        }
      }
      auto mod = parse_module();
      if (mod) {
        if (program->module_decl()) {
          diagnostics_.error(diag::kDuplicateModule, mod->location(),
                             "only one 'module' declaration is allowed per source file");
        } else if (seen_declaration || seen_import) {
          diagnostics_.error(diag::kUnexpectedToken, mod->location(),
                             "the 'module' declaration must be the first item in a source file");
        } else {
          program->set_module(move(mod));
        }
      }
      continue;
    }

    // `@cfg(...) import name;`: an excluded import is parsed for syntax but
    // never added to the program, so the resolver never loads its module.
    if (check(TokenKind::KwImport)) {
      reject_requires_outside_function();
      handle_module_advanced(seen_declaration);
      if (has_resource_annotation()) {
        if (seen_declaration) {
          error_at(peek(), diag::kUnexpectedToken,
                   "module-level resource annotations must appear before the "
                   "first declaration");
        } else {
          apply_resources_to_program();
        }
      }
      auto imp = parse_import();
      if (imp) {
        if (seen_declaration) {
          diagnostics_.error(diag::kUnexpectedToken, imp->location(),
                             "import statements must appear before any declaration");
        }
        if (cfg_active) program->imports().push_back(move(imp));
      }
      seen_import = true;
      continue;
    }

    if (repr_c && !check(TokenKind::KwStruct)) {
      error_at(peek(), diag::kExpectedToken,
               "expected 'struct' after '@repr(C)'");
      continue;
    }

    // `static_assert(condition, "message");`: a module-scope compile-time check.
    if (check(TokenKind::Identifier) && peek().text == "static_assert" &&
        peek(1).kind == TokenKind::LParen) {
      reject_requires_outside_function();
      reject_advanced_outside_function();
      reject_resources_outside_function();
      seen_declaration = true;
      const Token assert_tok = advance();
      advance();  // '('
      ExprPtr condition = parse_expression();
      std::string message;
      bool has_message = false;
      if (match(TokenKind::Comma)) {
        has_message = true;
        if (check(TokenKind::StringLiteral)) {
          message = advance().string_value;
        } else {
          error_at(peek(), diag::kExpectedToken,
                   "expected a string literal message in 'static_assert'");
          if (!check(TokenKind::RParen) && !check(TokenKind::EndOfFile))
            advance();
        }
      }
      expect(TokenKind::RParen, "to close 'static_assert'");
      expect(TokenKind::Semicolon, "after 'static_assert'");
      StaticAssertDecl decl;
      decl.condition = move(condition);
      decl.message = move(message);
      decl.has_message = has_message;
      decl.location = assert_tok.location;
      if (cfg_active) program->static_asserts().push_back(move(decl));
      continue;
    }

    // `comptime <type> function <name>(...):` marks a compile-time function.
    if (check(TokenKind::Identifier) && peek().text == "comptime" &&
        !(peek(1).kind == TokenKind::LParen || peek(1).kind == TokenKind::Equal ||
          peek(1).kind == TokenKind::Dot)) {
      seen_declaration = true;
      advance();  // 'comptime'
      const size_t before = position_;
      unique_ptr<FunctionDecl> function =
          parse_function(vis, /*external=*/false, /*prototype=*/false,
                         /*member=*/false, /*comptime=*/true);
      if (function) {
        apply_requires(*function);
        apply_resources_to_function(*function);
        apply_advanced_to_function(*function);
        if (!cfg_active) {
          record_excluded_declaration(*program, "comptime function",
                                      function->name(), function->location(),
                                      cfg_predicates);
        } else if (!report_cfg_conflict(*program, "comptime function",
                                        function_cfg_key(*function),
                                        function->location(), cfg_guarded,
                                        cfg_predicates, function->name())) {
          program->functions().push_back(move(function));
        }
      }
      if (position_ == before) advance();
      continue;
    }

    // `extern <type> function <name>(...);` declares a symbol that lives in the C
    // object the program links against. It is a declaration, so it may appear
    // wherever a function may and carries no body.
    if (check(TokenKind::KwExtern)) {
      seen_declaration = true;
      const size_t before = position_;
      unique_ptr<FunctionDecl> function = parse_function(vis, /*external=*/true);
      if (function) {
        apply_requires(*function);
        apply_resources_to_function(*function);
        apply_advanced_to_function(*function);
        if (!cfg_active) {
          record_excluded_declaration(*program, "extern function",
                                      function->name(), function->location(),
                                      cfg_predicates);
        } else if (!report_cfg_conflict(*program, "extern function",
                                        function_cfg_key(*function),
                                        function->location(), cfg_guarded,
                                        cfg_predicates, function->name())) {
          program->functions().push_back(move(function));
        }
      }
      if (position_ == before) advance();
      continue;
    }

    // `@repr(C) struct Name { ... }` pins the declaration's byte layout to the
    // C ABI's; `@cfg(...)` guards the declaration for conditional compilation.
    // A declaration excluded by `@cfg` is parsed completely (so syntax errors
    // are still reported) but is not added to the program and registers no
    // parser state that later declarations could observe.
    if (check(TokenKind::KwStruct)) {
      reject_requires_outside_function();
      reject_advanced_outside_function();
      reject_resources_outside_function();
      seen_declaration = true;
      unique_ptr<StructDecl> s = parse_struct(vis, repr_c, program.get());
      if (s) {
        if (!cfg_active) {
          record_excluded_declaration(*program, "struct", s->name(),
                                      s->location(), cfg_predicates);
        } else if (!report_cfg_conflict(*program, "struct", s->name(),
                                        s->location(), cfg_guarded,
                                        cfg_predicates)) {
          program->structs().push_back(move(s));
        }
      }
      continue;
    }
    if (check(TokenKind::KwType)) {
      reject_requires_outside_function();
      reject_advanced_outside_function();
      reject_resources_outside_function();
      seen_declaration = true;
      parse_type_alias(vis, *program, cfg_active, cfg_guarded, cfg_predicates);
      continue;
    }
    if (check(TokenKind::KwEnum)) {
      reject_requires_outside_function();
      reject_advanced_outside_function();
      reject_resources_outside_function();
      seen_declaration = true;
      unique_ptr<EnumDecl> e = parse_enum(vis, *program);
      if (e) {
        if (!cfg_active) {
          record_excluded_declaration(*program, "enum", e->name(),
                                      e->location(), cfg_predicates);
        } else if (!report_cfg_conflict(*program, "enum", e->name(),
                                        e->location(), cfg_guarded,
                                        cfg_predicates)) {
          program->enums().push_back(move(e));
        }
      }
      continue;
    }
    if (check(TokenKind::KwClass)) {
      reject_requires_outside_function();
      reject_advanced_outside_function();
      reject_resources_outside_function();
      seen_declaration = true;
      unique_ptr<ClassDecl> c = parse_class(vis, *program);
      if (c) {
        if (!cfg_active) {
          record_excluded_declaration(*program, "class", c->name(),
                                      c->location(), cfg_predicates);
        } else if (!report_cfg_conflict(*program, "class", c->name(),
                                        c->location(), cfg_guarded,
                                        cfg_predicates)) {
          desugar_class_methods(*c, *program);
          program->classes().push_back(move(c));
        }
      }
      continue;
    }
    // `impl Interface for T` and the generic `impl<T> Interface for T<U>` both
    // open a declaration, so the lookahead has to accept the type parameter list
    // as well as the bare interface name.
    if (check(TokenKind::Identifier) && peek().text == "impl" &&
        (peek(1).kind == TokenKind::Identifier ||
         peek(1).kind == TokenKind::Less)) {
      reject_requires_outside_function();
      reject_advanced_outside_function();
      reject_resources_outside_function();
      seen_declaration = true;
      unique_ptr<ImplDecl> impl = parse_impl(vis, *program);
      if (impl) {
        const string impl_name = impl->interface_name() + " for " +
                                 impl->target_name();
        if (cfg_active &&
            !report_cfg_conflict(*program, "impl", impl_name,
                                 impl->location(), cfg_guarded, cfg_predicates)) {
          desugar_impl_methods(*impl, *program);
          program->impls().push_back(move(impl));
        }
      }
      continue;
    }
    if (check(TokenKind::KwTrait)) {
      reject_requires_outside_function();
      reject_advanced_outside_function();
      reject_resources_outside_function();
      seen_declaration = true;
      unique_ptr<TraitDecl> t = parse_trait(vis, *program);
      if (t) {
        if (!cfg_active) {
          record_excluded_declaration(*program, "trait", t->name(),
                                      t->location(), cfg_predicates);
        } else if (!report_cfg_conflict(*program, "trait", t->name(),
                                        t->location(), cfg_guarded,
                                        cfg_predicates)) {
          program->traits().push_back(move(t));
        }
      }
      continue;
    }
    if (check(TokenKind::KwInterface)) {
      reject_requires_outside_function();
      reject_advanced_outside_function();
      reject_resources_outside_function();
      seen_declaration = true;
      unique_ptr<InterfaceDecl> i = parse_interface(vis, *program);
      if (i) {
        if (!cfg_active) {
          record_excluded_declaration(*program, "interface", i->name(),
                                      i->location(), cfg_predicates);
        } else if (!report_cfg_conflict(*program, "interface", i->name(),
                                        i->location(), cfg_guarded,
                                        cfg_predicates)) {
          program->interfaces().push_back(move(i));
        }
      }
      continue;
    }
    if (check(TokenKind::KwConst)) {
      reject_requires_outside_function();
      reject_advanced_outside_function();
      reject_resources_outside_function();
      seen_declaration = true;
      unique_ptr<ConstDecl> c = parse_const(vis, cfg_active);
      if (c) {
        if (!cfg_active) {
          record_excluded_declaration(*program, "const", c->name(),
                                      c->location(), cfg_predicates);
        } else if (!report_cfg_conflict(*program, "const", c->name(),
                                        c->location(), cfg_guarded,
                                        cfg_predicates)) {
          program->consts().push_back(move(c));
        }
      }
      continue;
    }
    if (check(TokenKind::KwFunction)) {
      seen_declaration = true;
      error_at(peek(), kUnknownType,
               "function declaration requires an explicit return type before 'function'");
      advance();
      synchronize();
      continue;
    }
    // `Node* function build(...)` returns a pointer to a struct. The dispatch has
    // to look through the stars to see the `function` that makes this a
    // declaration, or a recursive builder could not be written at all.
    auto pointer_return_type_ahead = [&]() {
      if (!check(TokenKind::Identifier)) return false;
      size_t look = 1;
      while (peek(look).kind == TokenKind::Star) ++look;
      return peek(look).kind == TokenKind::KwFunction;
    };
    auto complex_return_type_ahead = [&]() {
      const size_t after = skip_type_tokens(0);
      if (after == 0) return false;
      size_t look = after;
      while (peek(look).kind == TokenKind::Star) ++look;
      return peek(look).kind == TokenKind::KwFunction;
    };
    if ((check(TokenKind::Identifier) && peek().text == "shared" &&
         (is_type_keyword(peek(1).kind) || peek(1).kind == TokenKind::Identifier)) ||
        (check(TokenKind::Identifier) && peek().text == "borrow" &&
         ((peek(1).kind == TokenKind::Identifier &&
           (is_type_keyword(peek(2).kind) || peek(2).kind == TokenKind::Identifier)) ||
          (peek(1).text == "mut" && peek(2).kind == TokenKind::Identifier &&
           (is_type_keyword(peek(3).kind) || peek(3).kind == TokenKind::Identifier)))) ||
        (check(TokenKind::Identifier) && peek().text == "owned" &&
         peek(1).kind == TokenKind::Identifier &&
         (is_type_keyword(peek(2).kind) || peek(2).kind == TokenKind::Identifier)) ||
        (check(TokenKind::Identifier) && peek().text == "owned_array" &&
         peek(1).kind == TokenKind::Less) ||
        (check(TokenKind::Identifier) && peek().text == "array_view" &&
         peek(1).kind == TokenKind::Less) ||
        // `Result<T, E> function name(...)` and `Task<T> function name(...)`:
        // declarations whose return type is generic.
        (check(TokenKind::Identifier) &&
         (peek().text == "Result" || peek().text == "Task") &&
         peek(1).kind == TokenKind::Less) ||
        check(TokenKind::KwAsync) || is_type_keyword(peek().kind) ||
        (check(TokenKind::KwFn) && peek(1).kind == TokenKind::LParen) ||
        (check(TokenKind::Identifier) && peek().text == "ptr" &&
         (peek(1).kind == TokenKind::KwFn || peek(1).kind == TokenKind::KwFunction)) ||
        (check(TokenKind::Identifier) &&
         (peek(1).kind == TokenKind::KwFunction || pointer_return_type_ahead() ||
          (peek().text == "managed" && peek(1).kind == TokenKind::Less))) ||
        complex_return_type_ahead()) {
      seen_declaration = true;
      const size_t before = position_;
      unique_ptr<FunctionDecl> function = parse_function(vis);
      if (function) {
        apply_requires(*function);
        apply_resources_to_function(*function);
        apply_advanced_to_function(*function);
        if (!cfg_active) {
          record_excluded_declaration(*program, "function", function->name(),
                                      function->location(), cfg_predicates);
        } else if (!report_cfg_conflict(*program, "function",
                                        function_cfg_key(*function),
                                        function->location(), cfg_guarded,
                                        cfg_predicates, function->name())) {
          program->functions().push_back(move(function));
        }
      }
      if (position_ == before) advance();
      continue;
    }
    error_at(peek(), diag::kUnexpectedToken,
             "expected a declaration, found " + describe_token(peek()));
    advance();
    synchronize();
  }

  desugar_async_functions(*program, diagnostics_);

  return program;
}

unique_ptr<ModuleDecl> Parser::parse_module() {
  const Token kw = advance();  // 'module'
  // `string` is a type keyword, but it is also the standard text module's name,
  // so a module may be spelled with it exactly as an import may.
  if (!check(TokenKind::Identifier) && !check(TokenKind::KwString)) {
    error_at(peek(), diag::kExpectedToken, "expected module name after 'module'");
    synchronize();
    return nullptr;
  }
  const Token name_tok = advance();
  expect(TokenKind::Semicolon, "after module declaration");
  return make_unique<ModuleDecl>(name_tok.text, kw.location);
}

unique_ptr<ConstDecl> Parser::parse_const(Visibility visibility, bool active) {
  const Token kw = advance();  // 'const'
  Type const_type = parse_type_annotation();
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kExpectedToken,
             "expected constant name after type in 'const' declaration");
    synchronize();
    return nullptr;
  }
  const Token name_tok = advance();
  if (active) declared_constants_.insert(name_tok.text);
  expect(TokenKind::Equal, "after constant name");
  ExprPtr value = parse_expression();
  expect(TokenKind::Semicolon, "after top-level 'const' declaration");
  return make_unique<ConstDecl>(const_type, name_tok.text, move(value), kw.location,
                                visibility);
}

unique_ptr<ImportDecl> Parser::parse_import() {
  const Token kw = advance();  // 'import'
  if (!check(TokenKind::Identifier) && !check(TokenKind::KwString) &&
      !check(TokenKind::StringLiteral)) {
    error_at(peek(), diag::kExpectedToken, "expected module name after 'import'");
    synchronize();
    return nullptr;
  }
  const Token mod_tok = advance();
  // `import "utils";` or `import "sub/file1" as gfxlib;` names the target
  // module with a string literal path. The literal's value is preserved
  // verbatim for the module resolver while an optional `as <ident>` clause
  // binds the imported namespace to a concise local alias.
  const bool is_path_import = mod_tok.kind == TokenKind::StringLiteral;
  string module_name = is_path_import ? mod_tok.string_value : mod_tok.text;
  string dotted_path = module_name;
  string item_name;
  string alias;

  // A dotted import path may be a legacy selective import
  // (`import module.item;`) or a package submodule
  // (`import package.submodule as alias;`). The parser preserves every
  // segment: the resolver decides which spelling it is by checking for an
  // exact mapping of the full dotted path before falling back to a selective
  // import of the first segment.
  if (match(TokenKind::Dot)) {
    if (!check(TokenKind::Identifier)) {
      error_at(peek(), diag::kExpectedToken, "expected member name after '.' in import");
      synchronize();
      return nullptr;
    }
    string rest = advance().text;
    dotted_path += "." + rest;
    while (match(TokenKind::Dot)) {
      if (!check(TokenKind::Identifier)) {
        error_at(peek(), diag::kExpectedToken,
                 "expected member name after '.' in import");
        synchronize();
        return nullptr;
      }
      const string segment = advance().text;
      rest += "." + segment;
      dotted_path += "." + segment;
    }
    item_name = rest;
  }

  if (match(TokenKind::KwAs)) {
    if (!check(TokenKind::Identifier)) {
      error_at(peek(), diag::kExpectedToken, "expected alias name after 'as' in import");
      synchronize();
      return nullptr;
    }
    alias = advance().text;
  }

  expect(TokenKind::Semicolon, "after import statement");
  return make_unique<ImportDecl>(move(module_name), move(item_name), move(alias),
                                 kw.location, is_path_import, move(dotted_path));
}

bool Parser::generic_argument_starts_value(size_t offset) const {
  const TokenKind kind = peek(offset).kind;
  if (kind == TokenKind::IntegerLiteral || kind == TokenKind::Plus ||
      kind == TokenKind::Minus) {
    return true;
  }
  if (kind != TokenKind::Identifier) return false;
  const string& text = peek(offset).text;
  const bool known_value =
      std::find(active_value_parameters_.begin(), active_value_parameters_.end(),
                text) != active_value_parameters_.end() ||
      declared_constants_.count(text) != 0;
  const TokenKind next = peek(offset + 1).kind;
  const bool arithmetic_follows =
      next == TokenKind::Plus || next == TokenKind::Minus ||
      next == TokenKind::Star || next == TokenKind::Slash ||
      next == TokenKind::Percent ||
      (next == TokenKind::LParen && known_value);
  return known_value || arithmetic_follows;
}

bool Parser::parse_function_generic_parameters(
    vector<string>& type_parameters, vector<GenericValueParameter>& value_parameters,
    vector<bool>& generic_parameter_order) {
  if (!match(TokenKind::Less)) return false;
  if (!check(TokenKind::Greater) && !check(TokenKind::GreaterGreater)) {
    do {
      if (check(TokenKind::Greater) || check(TokenKind::GreaterGreater)) break;
      if (match(TokenKind::KwConst)) {
        if (!check(TokenKind::Identifier)) {
          error_at(peek(), diag::kExpectedToken,
                   "expected a value parameter name after 'const', found " +
                       describe_token(peek()));
          break;
        }
        const Token name = advance();
        expect(TokenKind::Colon, "after the value parameter name");
        if (!check(TokenKind::KwInt)) {
          error_at(peek(), diag::kExpectedToken,
                   "compile-time value parameters currently support only 'int', found " +
                       describe_token(peek()));
        } else {
          advance();
        }
        value_parameters.push_back(GenericValueParameter{name.text, name.location});
        generic_parameter_order.push_back(true);
        continue;
      }
      if (!check(TokenKind::Identifier)) {
        error_at(peek(), diag::kExpectedToken,
                 "expected a type parameter name, found " + describe_token(peek()));
        break;
      }
      type_parameters.push_back(advance().text);
      generic_parameter_order.push_back(false);
    } while (match(TokenKind::Comma));
  }
  if (type_parameters.empty() && value_parameters.empty()) {
    error_at(peek(), diag::kExpectedToken,
             "generic parameter list '<...>' cannot be empty");
  }
  expect(TokenKind::Greater, "to close generic parameter list");
  return true;
}

vector<string> Parser::parse_type_parameter_list() {
  vector<string> type_parameters;
  if (!match(TokenKind::Less)) return type_parameters;
  if (!check(TokenKind::Greater) && !check(TokenKind::GreaterGreater)) {
    do {
      if (!check(TokenKind::Identifier)) {
        error_at(peek(), diag::kExpectedToken,
                 "expected a type parameter name, found " + describe_token(peek()));
        break;
      }
      type_parameters.push_back(advance().text);
    } while (match(TokenKind::Comma));
  }
  if (type_parameters.empty()) {
    error_at(peek(), diag::kExpectedToken,
             "generic parameter list '<...>' cannot be empty");
  }
  expect(TokenKind::Greater, "to close generic type parameter list");
  return type_parameters;
}

// `where T: Comparable, U: Printable`: the constraints a generic declaration puts
// on its type parameters. Every constraint is one type parameter and one trait or
// interface; a declaration that leaves the clause out is unconstrained, which is
// the same list, empty.
vector<TypeBound> Parser::parse_where_clause() {
  vector<TypeBound> bounds;
  if (!check(TokenKind::KwWhere)) return bounds;
  advance();  // 'where'
  if (check(TokenKind::LBrace) || check(TokenKind::Semicolon)) {
    error_at(peek(), diag::kExpectedToken,
             "a 'where' clause must constrain at least one type parameter");
    return bounds;
  }
  do {
    if (check(TokenKind::LBrace) || check(TokenKind::Semicolon)) break;
    if (!check(TokenKind::Identifier)) {
      error_at(peek(), diag::kExpectedToken,
               "expected a type parameter name in the 'where' clause, found " +
                   describe_token(peek()));
      break;
    }
    const Token parameter = advance();
    expect(TokenKind::Colon, "after the type parameter of a bound");
    auto parse_trait_name = [&]() -> string {
      if (!check(TokenKind::Identifier)) {
        error_at(peek(), diag::kExpectedToken,
                 "expected the trait or interface name a bound requires, found " +
                     describe_token(peek()));
        return {};
      }
      // A trait declared in another module is named `module.Trait`, so the dotted
      // spelling travels with the bound and Sema resolves it like any other name.
      string trait_name = advance().text;
      while (match(TokenKind::Dot)) {
        if (!check(TokenKind::Identifier)) {
          error_at(peek(), diag::kExpectedToken,
                   "expected a name after '.' in the bound's trait");
          break;
        }
        trait_name += "." + advance().text;
      }
      return trait_name;
    };
    auto parse_bound_entry = [&](bool continued) -> bool {
      string trait_name = parse_trait_name();
      if (trait_name.empty()) return false;
      TypeBound bound{parameter.text, std::move(trait_name), parameter.location,
                      continued};
      // `Iterator<Item = int>` and `Into<int>`: the angle-bracket tail carries
      // positional interface arguments and associated-type equality bindings.
      if (match(TokenKind::Less)) {
        while (!check(TokenKind::Greater) && !check(TokenKind::GreaterGreater) &&
               !check(TokenKind::EndOfFile)) {
          if (check(TokenKind::Identifier) && peek(1).kind == TokenKind::Equal) {
            const Token member = advance();
            advance();  // '='
            Type binding = parse_type_annotation();
            bound.associated_bindings.emplace_back(member.text, std::move(binding));
          } else {
            bound.interface_arguments.push_back(parse_type_annotation());
          }
          if (!match(TokenKind::Comma)) break;
        }
        expect(TokenKind::Greater, "after the interface bound's arguments");
      }
      bounds.push_back(std::move(bound));
      return true;
    };
    if (!parse_bound_entry(false)) break;
    // `T: A + B` requires both traits. The '+' marker records that these share
    // one clause, while a comma-separated `T: A, T: B` stays a duplicate.
    while (match(TokenKind::Plus)) {
      if (!parse_bound_entry(true)) break;
    }
  } while (match(TokenKind::Comma));
  return bounds;
}

bool Parser::lookahead_generic_expr_args(size_t start_offset,
                                         size_t& after_greater_offset) const {
  if (peek(start_offset).kind != TokenKind::Less) return false;
  // A generic call's '<' is attached to the name it follows. `a < b` is a
  // comparison, so requiring adjacency is what keeps `f(a < b, c > (d))` from
  // folding the argument list into the type arguments of `a<b, c>`.
  const size_t open_index = position_ + start_offset;
  if (open_index == 0) return false;
  const Token& attached = tokens_[open_index - 1];
  const Token& open = peek(start_offset);
  if (attached.location.offset + attached.location.length != open.location.offset)
    return false;
  int depth = 0;
  int grouping = 0;
  size_t pos = start_offset;
  while (true) {
    const TokenKind kind = peek(pos).kind;
    if (kind == TokenKind::EndOfFile) return false;
    // Angle brackets inside parentheses, brackets or braces belong to a nested
    // expression - a tuple type or an argument - and do not close this one.
    if (grouping == 0) {
      if (kind == TokenKind::Less) {
        ++depth;
      } else if (kind == TokenKind::Greater) {
        --depth;
      } else if (kind == TokenKind::GreaterGreater) {
        depth -= 2;
        if (depth < 0) return false;
      }
    }
    if (!(is_type_keyword(kind) || kind == TokenKind::Identifier ||
                 kind == TokenKind::LParen || kind == TokenKind::RParen ||
                 kind == TokenKind::LBracket || kind == TokenKind::RBracket ||
                 kind == TokenKind::IntegerLiteral || kind == TokenKind::Comma ||
                 kind == TokenKind::Dot || kind == TokenKind::Star ||
                 kind == TokenKind::KwFn || kind == TokenKind::Arrow ||
                 kind == TokenKind::KwFunction || kind == TokenKind::Less ||
                 kind == TokenKind::Greater ||
                 kind == TokenKind::GreaterGreater || kind == TokenKind::Plus ||
                 kind == TokenKind::Minus || kind == TokenKind::Slash ||
                 kind == TokenKind::Percent)) {
      return false;
    }
    if (kind == TokenKind::LParen || kind == TokenKind::LBracket ||
        kind == TokenKind::LBrace) {
      ++grouping;
    } else if (kind == TokenKind::RParen || kind == TokenKind::RBracket ||
               kind == TokenKind::RBrace) {
      if (grouping == 0) return false;
      --grouping;
    }
    ++pos;
    if (depth == 0 && grouping == 0) break;
  }
  after_greater_offset = pos;
  if ((peek(pos).kind == TokenKind::Dot ||
       peek(pos).kind == TokenKind::ColonColon) &&
      peek(pos + 1).kind == TokenKind::Identifier) {
    return true;
  }
  // `name<T, U>(args)` names a generic function's type arguments at the call
  // site, so a '(' after the closing '>' keeps the angle brackets in the call
  // rather than reading them as comparisons.
  if (peek(pos).kind == TokenKind::LParen) return true;
  return allow_struct_init_ && peek(pos).kind == TokenKind::LBrace;
}

vector<Type> Parser::parse_generic_type_arguments() {
  vector<Type> type_args;
  advance();  // '<'
  if (!check(TokenKind::Greater) && !check(TokenKind::GreaterGreater)) {
    do {
      if (check(TokenKind::Greater) || check(TokenKind::GreaterGreater)) break;
      type_args.push_back(parse_type_annotation());
    } while (match(TokenKind::Comma));
  }
  expect(TokenKind::Greater, "after generic type arguments");
  return type_args;
}

void Parser::parse_generic_call_arguments(
    vector<Type>& type_arguments, vector<ExprPtr>& value_arguments,
    vector<bool>& generic_argument_order) {
  advance();  // '<'
  if (!check(TokenKind::Greater) && !check(TokenKind::GreaterGreater)) {
    do {
      if (check(TokenKind::Greater) || check(TokenKind::GreaterGreater)) break;
      if (generic_argument_starts_value(0)) {
        value_arguments.push_back(parse_additive());
        generic_argument_order.push_back(true);
      } else {
        type_arguments.push_back(parse_type_annotation());
        generic_argument_order.push_back(false);
      }
    } while (match(TokenKind::Comma));
  }
  expect(TokenKind::Greater, "after generic call arguments");
}

bool Parser::parse_capability_name_annotation(
    const char* annotation_name, std::vector<std::string>& out_names,
    SourceLocation& out_location) {
  const Token at = advance();  // '@'
  if (check(TokenKind::Identifier)) advance();  // annotation name
  out_location = at.location;
  const std::string label = std::string("@") + annotation_name + "(...)";
  if (!match(TokenKind::LParen)) {
    error_at(peek(), diag::kExpectedToken,
             "expected '(' after '@" + std::string(annotation_name) + "'");
    return false;
  }
  bool ok = true;
  if (check(TokenKind::RParen)) {
    error_at(peek(), diag::kExpectedToken,
             "expected at least one capability name in '" + label + "'");
    advance();
    return false;
  }
  while (!check(TokenKind::EndOfFile) && !check(TokenKind::RParen)) {
    if (!check(TokenKind::StringLiteral)) {
      error_at(peek(), diag::kExpectedToken,
               "expected a string literal capability name in '" + label + "'");
      ok = false;
      while (!check(TokenKind::Comma) && !check(TokenKind::RParen) &&
             !check(TokenKind::EndOfFile)) {
        advance();
      }
    } else {
      const Token literal = advance();
      const std::string& name = literal.string_value;
      if (name.empty()) {
        error_at(literal, diag::kExpectedToken,
                 "capability names in '" + label + "' must not be empty");
        ok = false;
      } else if (std::find(out_names.begin(), out_names.end(), name) ==
                 out_names.end()) {
        out_names.push_back(name);
      }
    }
    if (!match(TokenKind::Comma)) break;
  }
  expect(TokenKind::RParen,
         "to close '@" + std::string(annotation_name) + "(...)'");
  return ok;
}

bool Parser::parse_non_negative_uint64_literal(const char* context,
                                               std::uint64_t& out_value) {
  out_value = 0;
  if (check(TokenKind::Minus)) {
    const Token minus_tok = advance();
    error_at(minus_tok, diag::kInvalidVerifySyntax,
             std::string("expected a non-negative integer literal in '") +
                 context + "'");
    if (check(TokenKind::IntegerLiteral)) advance();
    return false;
  }
  if (!check(TokenKind::IntegerLiteral)) {
    error_at(peek(), diag::kInvalidVerifySyntax,
             std::string("expected a non-negative integer literal in '") +
                 context + "'");
    return false;
  }
  const Token lit = advance();
  std::string digits;
  digits.reserve(lit.text.size());
  for (char c : lit.text) {
    if (c != '_') digits.push_back(c);
  }
  std::uint64_t base = 10;
  std::size_t start = 0;
  if (digits.size() >= 2 && digits[0] == '0') {
    if (digits[1] == 'x' || digits[1] == 'X') {
      base = 16;
      start = 2;
    } else if (digits[1] == 'b' || digits[1] == 'B') {
      base = 2;
      start = 2;
    } else if (digits[1] == 'o' || digits[1] == 'O') {
      base = 8;
      start = 2;
    }
  }
  if (start >= digits.size()) {
    error_at(lit, diag::kInvalidVerifySyntax,
             std::string("invalid integer literal in '") + context + "'");
    return false;
  }
  constexpr std::uint64_t kMax = std::numeric_limits<std::uint64_t>::max();
  std::uint64_t value = 0;
  for (std::size_t i = start; i < digits.size(); ++i) {
    const char c = digits[i];
    std::uint64_t d = 0;
    if (c >= '0' && c <= '9') {
      d = static_cast<std::uint64_t>(c - '0');
    } else if (c >= 'a' && c <= 'f') {
      d = static_cast<std::uint64_t>(10 + (c - 'a'));
    } else if (c >= 'A' && c <= 'F') {
      d = static_cast<std::uint64_t>(10 + (c - 'A'));
    } else {
      error_at(lit, diag::kInvalidVerifySyntax,
               std::string("invalid integer literal in '") + context + "'");
      return false;
    }
    if (d >= base) {
      error_at(lit, diag::kInvalidVerifySyntax,
               std::string("invalid integer literal in '") + context + "'");
      return false;
    }
    if (value > (kMax - d) / base) {
      error_at(lit, diag::kInvalidVerifySyntax,
               std::string("integer literal overflows unsigned 64-bit range in '") +
                   context + "'");
      return false;
    }
    value = value * base + d;
  }
  out_value = value;
  return true;
}

bool Parser::parse_flag_annotation(const char* annotation_name,
                                  SourceLocation& out_location) {
  const Token at = advance();  // '@'
  if (check(TokenKind::Identifier)) advance();  // annotation name
  out_location = at.location;
  if (check(TokenKind::LParen)) {
    error_at(peek(), diag::kInvalidVerifySyntax,
             std::string("'@") + annotation_name + "' takes no arguments");
    int depth = 0;
    while (!check(TokenKind::EndOfFile)) {
      if (check(TokenKind::LParen)) ++depth;
      if (check(TokenKind::RParen)) {
        --depth;
        advance();
        if (depth <= 0) break;
        continue;
      }
      advance();
    }
    return false;
  }
  return true;
}

bool Parser::parse_liveness_annotation(LivenessAnnotation& out_liveness) {
  const Token at = advance();  // '@'
  if (check(TokenKind::Identifier)) advance();  // 'liveness'
  out_liveness = LivenessAnnotation{};
  out_liveness.location = at.location;
  if (!match(TokenKind::LParen)) {
    error_at(peek(), diag::kInvalidVerifySyntax,
             "expected '(' after '@liveness'");
    return false;
  }
  bool ok = true;
  if (!check(TokenKind::StringLiteral)) {
    error_at(peek(), diag::kInvalidVerifySyntax,
             "expected a non-empty string literal property in '@liveness(\"property\")'");
    ok = false;
    while (!check(TokenKind::Comma) && !check(TokenKind::RParen) &&
           !check(TokenKind::EndOfFile)) {
      advance();
    }
  } else {
    const Token lit = advance();
    if (lit.string_value.empty()) {
      error_at(lit, diag::kInvalidVerifySyntax,
               "liveness property name in '@liveness(...)' must not be empty");
      ok = false;
    } else {
      out_liveness.property = lit.string_value;
    }
  }
  if (check(TokenKind::Comma)) {
    error_at(peek(), diag::kInvalidVerifySyntax,
             "unexpected extra argument in '@liveness(\"property\")'");
    ok = false;
    while (!check(TokenKind::RParen) && !check(TokenKind::EndOfFile)) advance();
  }
  expect(TokenKind::RParen, "to close '@liveness(...)'");
  return ok;
}

bool Parser::parse_budget_annotation(ResourceBudgetAnnotation& out_budget) {
  const Token at = advance();  // '@'
  if (check(TokenKind::Identifier)) advance();  // 'budget'
  out_budget = ResourceBudgetAnnotation{};
  out_budget.location = at.location;
  if (!match(TokenKind::LParen)) {
    error_at(peek(), diag::kInvalidVerifySyntax,
             "expected '(' after '@budget'");
    return false;
  }
  bool ok = true;
  if (check(TokenKind::RParen) || check(TokenKind::EndOfFile)) {
    error_at(peek(), diag::kInvalidVerifySyntax,
             "expected budget kind and limit in '@budget(\"<kind>\", <limit>)'");
    if (check(TokenKind::RParen)) advance();
    return false;
  }
  if (!check(TokenKind::StringLiteral)) {
    error_at(peek(), diag::kInvalidVerifySyntax,
             "expected a string literal budget kind in '@budget(...)'");
    ok = false;
    while (!check(TokenKind::Comma) && !check(TokenKind::RParen) &&
           !check(TokenKind::EndOfFile)) {
      advance();
    }
  } else {
    const Token kind_tok = advance();
    const std::string& kind = kind_tok.string_value;
    if (kind != "alloc" && kind != "heap" && kind != "stack" &&
        kind != "exec" && kind != "recursion") {
      error_at(kind_tok, diag::kInvalidVerifySyntax,
               "unknown budget kind '" + kind +
                   "' in '@budget(...)'; expected one of \"alloc\", \"heap\", "
                   "\"stack\", \"exec\", or \"recursion\"");
      ok = false;
    } else {
      out_budget.kind = kind;
    }
  }
  if (!match(TokenKind::Comma)) {
    error_at(peek(), diag::kInvalidVerifySyntax,
             "expected ',' and non-negative integer limit in '@budget(...)'");
    ok = false;
    while (!check(TokenKind::RParen) && !check(TokenKind::EndOfFile)) advance();
    if (check(TokenKind::RParen)) advance();
    return false;
  }
  std::uint64_t limit = 0;
  if (!parse_non_negative_uint64_literal("@budget(...)", limit)) {
    ok = false;
    while (!check(TokenKind::RParen) && !check(TokenKind::EndOfFile)) advance();
  } else {
    out_budget.limit = limit;
    out_budget.has_limit = true;
  }
  if (check(TokenKind::Comma)) {
    error_at(peek(), diag::kInvalidVerifySyntax,
             "unexpected extra argument in '@budget(\"<kind>\", <limit>)'");
    ok = false;
    while (!check(TokenKind::RParen) && !check(TokenKind::EndOfFile)) advance();
  }
  expect(TokenKind::RParen, "to close '@budget(...)'");
  return ok;
}

bool Parser::parse_deadline_annotation(DeadlineAnnotation& out_deadline) {
  const Token at = advance();  // '@'
  if (check(TokenKind::Identifier)) advance();  // 'deadline'
  out_deadline = DeadlineAnnotation{};
  out_deadline.location = at.location;
  if (!match(TokenKind::LParen)) {
    error_at(peek(), diag::kInvalidVerifySyntax,
             "expected '(' after '@deadline'");
    return false;
  }
  bool ok = true;
  if (check(TokenKind::RParen) || check(TokenKind::EndOfFile)) {
    error_at(peek(), diag::kInvalidVerifySyntax,
             "expected a non-negative integer millisecond value in '@deadline(...)'");
    if (check(TokenKind::RParen)) advance();
    return false;
  }
  std::uint64_t budget_ms = 0;
  if (!parse_non_negative_uint64_literal("@deadline(...)", budget_ms)) {
    ok = false;
    while (!check(TokenKind::RParen) && !check(TokenKind::EndOfFile)) advance();
  } else {
    out_deadline.budget_ms = budget_ms;
  }
  if (check(TokenKind::Comma)) {
    error_at(peek(), diag::kInvalidVerifySyntax,
             "unexpected extra argument in '@deadline(<ms>)'");
    ok = false;
    while (!check(TokenKind::RParen) && !check(TokenKind::EndOfFile)) advance();
  }
  expect(TokenKind::RParen, "to close '@deadline(...)'");
  return ok;
}

bool Parser::parse_lock_order_annotation(LockOrderAnnotation& out_order) {
  const Token at = advance();  // '@'
  if (check(TokenKind::Identifier)) advance();  // 'lock_order'
  out_order = LockOrderAnnotation{};
  out_order.location = at.location;
  if (!match(TokenKind::LParen)) {
    error_at(peek(), diag::kInvalidVerifySyntax,
             "expected '(' after '@lock_order'");
    return false;
  }
  bool ok = true;
  if (check(TokenKind::RParen) || check(TokenKind::EndOfFile)) {
    error_at(peek(), diag::kInvalidVerifySyntax,
             "expected at least two lock names in '@lock_order(...)'");
    if (check(TokenKind::RParen)) advance();
    return false;
  }
  while (!check(TokenKind::EndOfFile) && !check(TokenKind::RParen)) {
    if (!check(TokenKind::StringLiteral)) {
      error_at(peek(), diag::kInvalidVerifySyntax,
               "expected a string literal lock name in '@lock_order(...)'");
      ok = false;
      while (!check(TokenKind::Comma) && !check(TokenKind::RParen) &&
             !check(TokenKind::EndOfFile)) {
        advance();
      }
    } else {
      const Token lit = advance();
      const std::string& lock_name = lit.string_value;
      if (lock_name.empty()) {
        error_at(lit, diag::kInvalidVerifySyntax,
                 "lock names in '@lock_order(...)' must not be empty");
        ok = false;
      } else if (std::find(out_order.locks.begin(), out_order.locks.end(),
                           lock_name) != out_order.locks.end()) {
        error_at(lit, diag::kInvalidVerifySyntax,
                 "duplicate lock name '" + lock_name +
                     "' in '@lock_order(...)'");
        ok = false;
      } else {
        out_order.locks.push_back(lock_name);
      }
    }
    if (!match(TokenKind::Comma)) break;
  }
  if (ok && out_order.locks.size() < 2) {
    error_at(at, diag::kInvalidVerifySyntax,
             "'@lock_order(...)' requires at least two lock names");
    ok = false;
  }
  expect(TokenKind::RParen, "to close '@lock_order(...)'");
  return ok;
}

bool Parser::parse_member_annotations(MemberAnnotations& annotations,
                                      bool allow_visibility, bool allow_static,
                                      const char* owner) {
  bool ok = true;
  while (true) {
    if (allow_visibility &&
        (check(TokenKind::KwPublic) || check(TokenKind::KwPrivate))) {
      if (check(TokenKind::KwPrivate)) {
        annotations.visibility = Visibility::Private;
        advance();
      } else {
        annotations.visibility = Visibility::Public;
        advance();
      }
      continue;
    }
    if (allow_static && check(TokenKind::KwStatic)) {
      annotations.is_static = true;
      advance();
      continue;
    }
    if (check(TokenKind::At)) {
      if (peek(1).kind == TokenKind::Identifier && peek(1).text == "cfg" &&
          peek(2).kind == TokenKind::LParen) {
        advance();  // '@'
        string rendered;
        const bool active = parse_cfg_annotation(&rendered);
        annotations.cfg_guarded = true;
        if (!active) annotations.cfg_active = false;
        if (!annotations.predicates.empty()) annotations.predicates += " ";
        annotations.predicates += rendered;
        continue;
      }
      if (peek(1).kind == TokenKind::Identifier && peek(1).text == "requires" &&
          peek(2).kind == TokenKind::LParen) {
        advance();  // '@'
        vector<string> names;
        SourceLocation location;
        if (parse_capability_name_annotation("requires", names, location)) {
          annotations.has_requires_annotation = true;
          if (!annotations.requires_location.is_valid()) {
            annotations.requires_location = location;
          }
          for (const string& name : names) {
            if (std::find(annotations.requires_capabilities.begin(),
                          annotations.requires_capabilities.end(),
                          name) == annotations.requires_capabilities.end()) {
              annotations.requires_capabilities.push_back(name);
            }
          }
        }
        continue;
      }
      if (peek(1).kind == TokenKind::Identifier && peek(1).text == "budget" &&
          peek(2).kind == TokenKind::LParen) {
        ResourceBudgetAnnotation budget;
        if (parse_budget_annotation(budget)) {
          annotations.resource_budgets.push_back(std::move(budget));
        }
        continue;
      }
      if (peek(1).kind == TokenKind::Identifier && peek(1).text == "deadline" &&
          peek(2).kind == TokenKind::LParen) {
        DeadlineAnnotation deadline;
        if (parse_deadline_annotation(deadline)) {
          annotations.deadline_annotation = std::move(deadline);
          annotations.has_deadline_annotation = true;
        }
        continue;
      }
      if (peek(1).kind == TokenKind::Identifier &&
          peek(1).text == "lock_order" &&
          peek(2).kind == TokenKind::LParen) {
        LockOrderAnnotation order;
        if (parse_lock_order_annotation(order)) {
          annotations.lock_orders.push_back(std::move(order));
        }
        continue;
      }
      error_at(peek(), diag::kExpectedToken,
               string("expected '@cfg(...)', '@requires(...)', '@budget(...)', "
                      "'@deadline(...)' or '@lock_order(...)' before a member of ") +
                   owner);
      ok = false;
      // Consume the unsupported annotation so the member it guards is still
      // parsed, then excluded rather than turned into a cascade of errors.
      advance();
      if (check(TokenKind::Identifier)) advance();
      if (check(TokenKind::LParen)) {
        int depth = 0;
        while (!check(TokenKind::EndOfFile)) {
          if (check(TokenKind::LParen)) ++depth;
          if (check(TokenKind::RParen)) {
            --depth;
            if (depth == 0) {
              advance();
              break;
            }
          }
          advance();
        }
      }
      continue;
    }
    break;
  }
  return ok;
}

unique_ptr<StructDecl> Parser::parse_struct(Visibility visibility, bool repr_c,
                                           Program* program) {
  const Token struct_tok = advance();  // 'struct'
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kExpectedToken, "expected struct name after 'struct'");
    synchronize();
    return nullptr;
  }
  const Token name_tok = advance();
  vector<string> type_parameters = parse_type_parameter_list();
  vector<TypeBound> bounds = parse_where_clause();
  expect(TokenKind::LBrace, "to open struct body");

  vector<Parameter> fields;
  unordered_map<string, CfgDeclarationRecord> field_decls;
  while (!check(TokenKind::RBrace) && !check(TokenKind::EndOfFile)) {
    const size_t before = position_;
    // A field is private unless the declaration says otherwise. `@cfg(...)`
    // may appear in any order with the visibility keyword and combines with
    // AND across repeated annotations.
    MemberAnnotations annotations;
    if (!parse_member_annotations(annotations, /*allow_visibility=*/true,
                                  /*allow_static=*/false, "struct")) {
      annotations.cfg_active = false;
    }
    if (annotations.has_requires_annotation) {
      error_at(peek(), diag::kExpectedToken,
               "expected a function declaration after '@requires(...)'");
    }
    if (annotations.has_resource_annotation()) {
      error_at(peek(), diag::kExpectedToken,
               "expected a method declaration after resource annotation");
    }
    // 17.1: fields use the same ownership qualifier grammar as parameters. `owned`
    // takes an optional resource domain; a borrowed field may also name one.
    bool borrowed = false;
    bool mutable_borrow = false;
    bool shared = false;
    bool owned_field = false;
    std::string resource_domain;
    if (check(TokenKind::Identifier) && peek().text == "borrow") {
      advance();
      borrowed = true;
      if (check(TokenKind::Identifier) && peek().text == "mut") {
        advance();
        mutable_borrow = true;
      }
      if (check(TokenKind::Identifier) &&
          (peek().text == "file" || peek().text == "socket" ||
           peek().text == "mutex" || peek().text == "mapping" ||
           peek().text == "secure"))
        resource_domain = advance().text;
    } else if (check(TokenKind::Identifier) && peek().text == "shared") {
      advance();
      shared = true;
    } else if (check(TokenKind::Identifier) && peek().text == "owned") {
      advance();
      owned_field = true;
      if (check(TokenKind::Identifier) &&
          (peek().text == "file" || peek().text == "socket" ||
           peek().text == "mutex" || peek().text == "mapping" ||
           peek().text == "secure"))
        resource_domain = advance().text;
    }
    Type field_type = parse_type_annotation();
    // `owned ptr T` becomes the owning pointer type, so move-only copying and
    // generated field destruction apply without a side table.
    if (owned_field && field_type.is_pointer() && !field_type.is_owned_pointer()) {
      field_type = resource_domain.empty()
          ? Type::owned_pointer_type(field_type.element_type())
          : Type::owned_pointer_type(field_type.element_type(), resource_domain);
    }
    // `shared ptr T` becomes the reference-counted pointer type, so copying and
    // destruction can see the field's ownership from the type alone.
    if (shared && field_type.is_pointer() && !field_type.is_shared_pointer())
      field_type = Type::shared_pointer_type(field_type.element_type());
    if (!check(TokenKind::Identifier)) {
      error_at(peek(), diag::kExpectedToken, "expected field name in struct");
      synchronize();
      break;
    }
    Token field_name = advance();
    expect(TokenKind::Semicolon, "after struct field declaration");
    if (!annotations.cfg_active) {
      if (program != nullptr) {
        record_excluded_declaration(*program, "field",
                                    name_tok.text + "." + field_name.text,
                                    field_name.location, annotations.predicates);
      }
    } else if (program == nullptr ||
               !report_cfg_conflict_in(field_decls, "field", field_name.text,
                                       field_name.location,
                                       annotations.cfg_guarded,
                                       annotations.predicates)) {
      fields.push_back(Parameter{field_name.text, field_type, field_name.location,
                                 borrowed, mutable_borrow, shared, resource_domain,
                                 false, false, annotations.visibility});
    }
    if (position_ == before) advance();
  }
  expect(TokenKind::RBrace, "to close struct body");
  return make_unique<StructDecl>(name_tok.text, move(fields), struct_tok.location,
                                visibility, move(type_parameters), repr_c,
                                move(bounds));
}

unique_ptr<EnumDecl> Parser::parse_enum(Visibility visibility, Program& program) {
  const Token enum_tok = advance();  // 'enum'
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kExpectedToken, "expected an enum name after 'enum'");
    synchronize();
    return nullptr;
  }
  const Token name = advance();
  vector<string> type_parameters = parse_type_parameter_list();
  vector<TypeBound> bounds = parse_where_clause();
  expect(TokenKind::LBrace, "to open the enum body");

  vector<Enumerator> enumerators;
  unordered_map<string, CfgDeclarationRecord> variant_decls;
  while (!check(TokenKind::RBrace) && !check(TokenKind::EndOfFile)) {
    const size_t before = position_;
    MemberAnnotations annotations;
    if (!parse_member_annotations(annotations, /*allow_visibility=*/false,
                                  /*allow_static=*/false, "enum")) {
      annotations.cfg_active = false;
    }
    if (annotations.has_requires_annotation) {
      error_at(peek(), diag::kExpectedToken,
               "expected a function declaration after '@requires(...)'");
    }
    if (annotations.has_resource_annotation()) {
      error_at(peek(), diag::kExpectedToken,
               "expected a method declaration after resource annotation");
    }
    if (!check(TokenKind::Identifier)) {
      error_at(peek(), diag::kExpectedToken,
               "expected an enumerator name, found " + describe_token(peek()));
      synchronize();
      break;
    }
    const Token label = advance();
    ExprPtr value = nullptr;
    vector<Type> payload_types;
    bool has_payload = false;
    if (match(TokenKind::LParen)) {
      has_payload = true;
      if (!check(TokenKind::RParen)) {
        do {
          if (check(TokenKind::RParen)) break;
          payload_types.push_back(parse_type_annotation());
        } while (match(TokenKind::Comma));
      }
      expect(TokenKind::RParen, "to close variant payload types");
    } else if (match(TokenKind::Equal)) {
      value = parse_expression();
    }
    if (!annotations.cfg_active) {
      record_excluded_declaration(program, "enum variant",
                                  name.text + "." + label.text,
                                  label.location, annotations.predicates);
    } else if (!report_cfg_conflict_in(variant_decls, "enum variant",
                                       label.text, label.location,
                                       annotations.cfg_guarded,
                                       annotations.predicates)) {
      enumerators.push_back(Enumerator{label.text, move(value),
                                       move(payload_types), has_payload,
                                       label.location});
    }
    if (!match(TokenKind::Comma)) break;
    if (position_ == before) advance();
  }
  expect(TokenKind::RBrace, "to close the enum body");
  return make_unique<EnumDecl>(name.text, move(enumerators), enum_tok.location,
                              visibility, move(type_parameters), move(bounds));
}

// Fields and methods differ only after the type, so a member is classified by
// whether the `function` keyword appears before its terminator.
unique_ptr<ClassDecl> Parser::parse_class(Visibility visibility, Program& program) {
  const Token class_tok = advance();  // 'class'
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kExpectedToken, "expected a class name after 'class'");
    synchronize();
    return nullptr;
  }
  const Token name = advance();
  // `class Box<T>`: a class may name type parameters, exactly as a struct and
  // an interface may; each instance is one concrete struct.
  vector<string> type_parameters;
  if (check(TokenKind::Less)) type_parameters = parse_type_parameter_list();
  vector<TypeBound> bounds = parse_where_clause();
  expect(TokenKind::LBrace, "to open the class body");

  vector<Parameter> fields;
  vector<unique_ptr<FunctionDecl>> methods;
  unordered_map<string, CfgDeclarationRecord> field_decls;
  unordered_map<string, CfgDeclarationRecord> method_decls;
  while (!check(TokenKind::RBrace) && !check(TokenKind::EndOfFile)) {
    const size_t before = position_;
    // A member is private unless it says otherwise; `public` shares it with
    // other modules and `private` states the default. A `static` method acts
    // on the class rather than on an instance. `@cfg(...)` may appear in any
    // order with the other annotations.
    MemberAnnotations annotations;
    if (!parse_member_annotations(annotations, /*allow_visibility=*/true,
                                  /*allow_static=*/true, "class")) {
      annotations.cfg_active = false;
    }
    const bool is_static = annotations.is_static;
    bool is_method = false;
    {
      int depth = 0;
      for (size_t look = 0; look < 256; ++look) {
        const TokenKind kind = peek(look).kind;
        if (kind == TokenKind::EndOfFile) break;
        if (kind == TokenKind::LParen || kind == TokenKind::LBracket) ++depth;
        else if (kind == TokenKind::RParen || kind == TokenKind::RBracket) --depth;
        if (depth > 0) continue;
        if (kind == TokenKind::KwFunction) {
          is_method = true;
          break;
        }
        if (kind == TokenKind::Semicolon || kind == TokenKind::LBrace) break;
      }
    }
    if (is_method) {
      unique_ptr<FunctionDecl> method = parse_function(
          annotations.visibility, /*external=*/false, /*prototype=*/false,
          /*member=*/true);
      if (method) {
        method->set_static(is_static);
        if (annotations.has_requires_annotation) {
          method->set_requires_capabilities(annotations.requires_capabilities,
                                            annotations.requires_location);
        }
        for (ResourceBudgetAnnotation& budget : annotations.resource_budgets) {
          method->add_resource_budget(std::move(budget));
        }
        if (annotations.has_deadline_annotation) {
          method->set_deadline_annotation(annotations.deadline_annotation);
        }
        for (LockOrderAnnotation& order : annotations.lock_orders) {
          method->add_lock_order(std::move(order));
        }
        if (!annotations.cfg_active) {
          record_excluded_declaration(program, "method",
                                      name.text + "." + method->name(),
                                      method->location(),
                                      annotations.predicates);
        } else if (!report_cfg_conflict_in(
                       method_decls, "method", function_cfg_key(*method),
                       method->location(), annotations.cfg_guarded,
                       annotations.predicates, method->name())) {
          methods.push_back(move(method));
        }
      }
    } else {
      if (annotations.has_requires_annotation) {
        error_at(peek(), diag::kExpectedToken,
                 "expected a function declaration after '@requires(...)'");
      }
      if (annotations.has_resource_annotation()) {
        error_at(peek(), diag::kExpectedToken,
                 "expected a method declaration after resource annotation");
      }
      if (is_static) {
        error_at(peek(), diag::kExpectedToken,
                 "expected 'function' after 'static' in the class body");
        synchronize();
        continue;
      }
      const Token field_start = peek();
      const Type field_type = parse_type_annotation();
      if (!check(TokenKind::Identifier)) {
        error_at(peek(), diag::kExpectedToken,
                 "expected a field name, found " + describe_token(peek()));
        synchronize();
        break;
      }
      const Token field_name = advance();
      expect(TokenKind::Semicolon, "after the field declaration");
      if (!annotations.cfg_active) {
        record_excluded_declaration(program, "field",
                                    name.text + "." + field_name.text,
                                    field_name.location,
                                    annotations.predicates);
      } else if (!report_cfg_conflict_in(field_decls, "field", field_name.text,
                                         field_name.location,
                                         annotations.cfg_guarded,
                                         annotations.predicates)) {
        fields.push_back(Parameter{field_name.text, field_type,
                                   field_start.location, false, false, false,
                                   std::string(), false, false,
                                   annotations.visibility});
      }
    }
    if (position_ == before) advance();
  }
  expect(TokenKind::RBrace, "to close the class body");
  return make_unique<ClassDecl>(name.text, move(fields), move(methods), class_tok.location,
                                visibility, move(type_parameters), move(bounds));
}

vector<unique_ptr<FunctionDecl>> Parser::parse_prototype_members(
    const char* owner, Program& program, const string& qualified_owner) {
  vector<unique_ptr<FunctionDecl>> members;
  unordered_map<string, CfgDeclarationRecord> method_decls;
  while (!check(TokenKind::RBrace) && !check(TokenKind::EndOfFile)) {
    const size_t before = position_;
    MemberAnnotations annotations;
    annotations.visibility = Visibility::Public;
    if (!parse_member_annotations(annotations, /*allow_visibility=*/false,
                                  /*allow_static=*/false, owner)) {
      annotations.cfg_active = false;
    }
    unique_ptr<FunctionDecl> signature =
        parse_function(Visibility::Public, /*external=*/false, /*prototype=*/true);
    if (signature) {
      if (annotations.has_requires_annotation) {
        signature->set_requires_capabilities(annotations.requires_capabilities,
                                             annotations.requires_location);
      }
      for (ResourceBudgetAnnotation& budget : annotations.resource_budgets) {
        signature->add_resource_budget(std::move(budget));
      }
      if (annotations.has_deadline_annotation) {
        signature->set_deadline_annotation(annotations.deadline_annotation);
      }
      for (LockOrderAnnotation& order : annotations.lock_orders) {
        signature->add_lock_order(std::move(order));
      }
      if (!annotations.cfg_active) {
        record_excluded_declaration(program, "method",
                                    qualified_owner + "." + signature->name(),
                                    signature->location(),
                                    annotations.predicates);
      } else if (!report_cfg_conflict_in(
                     method_decls, "method", function_cfg_key(*signature),
                     signature->location(), annotations.cfg_guarded,
                     annotations.predicates, signature->name())) {
        members.push_back(move(signature));
      }
    } else {
      error_at(peek(), diag::kExpectedToken,
               std::string("expected a method signature in the ") + owner + " body, found " +
                   describe_token(peek()));
      synchronize();
    }
    if (position_ == before) advance();
  }
  expect(TokenKind::RBrace, std::string("to close the ") + owner + " body");
  return members;
}

void Parser::parse_type_alias(Visibility visibility, Program& program,
                              bool active, bool cfg_guarded,
                              const string& predicate) {
  advance();  // 'type'
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kExpectedToken, "expected an alias name after 'type'");
    synchronize();
    return;
  }
  const Token name = advance();
  vector<string> type_parameters;
  if (check(TokenKind::Less)) type_parameters = parse_type_parameter_list();
  if (!match(TokenKind::Equal)) {
    error_at(peek(), diag::kExpectedToken,
             "expected '=' after 'type " + name.text + "'");
    synchronize();
    return;
  }
  const Type target = parse_type_annotation();
  expect(TokenKind::Semicolon, "to close the type alias");
  if (!target.is_valid()) return;
  if (!active) {
    record_excluded_declaration(program, "type alias", name.text,
                                name.location, predicate);
    return;
  }
  if (report_cfg_conflict(program, "type alias", name.text, name.location,
                          cfg_guarded, predicate)) {
    return;
  }
  if (!declared_type_aliases_.insert(name.text).second) {
    diagnostics_.error(diag::kDuplicateName, name.location,
                       "type alias '" + name.text + "' is declared more than once");
    return;
  }
  // Only a plain alias is folded here; a parameterized target keeps its type
  // variables for Sema to substitute per use.
  if (type_parameters.empty()) type_aliases_.emplace(name.text, target);
  program.type_aliases().push_back(Program::TypeAliasDecl{
      name.text, target, name.location, visibility, type_parameters});
}

unique_ptr<TraitDecl> Parser::parse_trait(Visibility visibility, Program& program) {
  const Token trait_tok = advance();  // 'trait'
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kExpectedToken, "expected a trait name after 'trait'");
    synchronize();
    return nullptr;
  }
  const Token name = advance();
  expect(TokenKind::LBrace, "to open the trait body");
  vector<unique_ptr<FunctionDecl>> methods =
      parse_prototype_members("trait", program, name.text);
  return make_unique<TraitDecl>(name.text, move(methods), trait_tok.location, visibility);
}

unique_ptr<InterfaceDecl> Parser::parse_interface(Visibility visibility, Program& program) {
  const Token interface_tok = advance();  // 'interface'
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kExpectedToken, "expected an interface name after 'interface'");
    synchronize();
    return nullptr;
  }
  const Token name = advance();
  vector<string> type_parameters;
  if (check(TokenKind::Less)) type_parameters = parse_type_parameter_list();
  // `interface Growable : Container, Sized { ... }`: every named superinterface
  // contributes its methods and associated types to the composed contract.
  vector<InterfaceRequirement> superinterfaces;
  if (match(TokenKind::Colon)) {
    do {
      if (!check(TokenKind::Identifier)) {
        error_at(peek(), diag::kExpectedToken,
                 "expected a superinterface name after ':' in the interface header");
        break;
      }
      const Token super_token = advance();
      string super_name = super_token.text;
      while (match(TokenKind::Dot)) {
        if (!check(TokenKind::Identifier)) {
          error_at(peek(), diag::kExpectedToken,
                   "expected a name after '.' in the superinterface name");
          break;
        }
        super_name += "." + advance().text;
      }
      vector<Type> super_arguments;
      if (check(TokenKind::Less)) super_arguments = parse_generic_type_arguments();
      superinterfaces.push_back(InterfaceRequirement{
          std::move(super_name), std::move(super_arguments), super_token.location});
    } while (match(TokenKind::Comma));
  }
  expect(TokenKind::LBrace, "to open the interface body");
  vector<AssociatedTypeDecl> associated_types;
  vector<unique_ptr<FunctionDecl>> methods;
  unordered_map<string, CfgDeclarationRecord> assoc_decls;
  unordered_map<string, CfgDeclarationRecord> method_decls;
  while (!check(TokenKind::RBrace) && !check(TokenKind::EndOfFile)) {
    const size_t before = position_;
    MemberAnnotations annotations;
    annotations.visibility = Visibility::Public;
    if (!parse_member_annotations(annotations, /*allow_visibility=*/false,
                                  /*allow_static=*/false, "interface")) {
      annotations.cfg_active = false;
    }
    if (check(TokenKind::KwType)) {
      if (annotations.has_requires_annotation) {
        error_at(peek(), diag::kExpectedToken,
                 "expected a function declaration after '@requires(...)'");
      }
      if (annotations.has_resource_annotation()) {
        error_at(peek(), diag::kExpectedToken,
                 "expected a method declaration after resource annotation");
      }
      const Token type_token = advance();  // 'type'
      if (!check(TokenKind::Identifier)) {
        error_at(peek(), diag::kExpectedToken,
                 "expected an associated type name after 'type' in the interface body");
        if (!check(TokenKind::RBrace) && !check(TokenKind::EndOfFile)) advance();
      } else {
        const Token member = advance();
        expect(TokenKind::Semicolon, "after the associated type declaration");
        if (!annotations.cfg_active) {
          record_excluded_declaration(program, "associated type",
                                      name.text + "." + member.text,
                                      type_token.location,
                                      annotations.predicates);
        } else if (!report_cfg_conflict_in(assoc_decls, "associated type",
                                           member.text, type_token.location,
                                           annotations.cfg_guarded,
                                           annotations.predicates)) {
          bool duplicate = false;
          for (const AssociatedTypeDecl& existing : associated_types)
            if (existing.name == member.text) duplicate = true;
          if (duplicate) {
            diagnostics_.error(diag::kDuplicateName, type_token.location,
                               "interface '" + name.text +
                                   "' declares associated type '" + member.text +
                                   "' more than once");
          } else {
            associated_types.push_back(
                AssociatedTypeDecl{member.text, type_token.location});
          }
        }
      }
    } else {
      unique_ptr<FunctionDecl> method = parse_function(
          Visibility::Public, /*external=*/false, /*prototype=*/true,
          /*member=*/true, /*comptime=*/false, /*allow_body=*/true);
      if (method) {
        if (annotations.has_requires_annotation) {
          method->set_requires_capabilities(annotations.requires_capabilities,
                                            annotations.requires_location);
        }
        for (ResourceBudgetAnnotation& budget : annotations.resource_budgets) {
          method->add_resource_budget(std::move(budget));
        }
        if (annotations.has_deadline_annotation) {
          method->set_deadline_annotation(annotations.deadline_annotation);
        }
        for (LockOrderAnnotation& order : annotations.lock_orders) {
          method->add_lock_order(std::move(order));
        }
        if (!annotations.cfg_active) {
          record_excluded_declaration(program, "method",
                                      name.text + "." + method->name(),
                                      method->location(),
                                      annotations.predicates);
        } else if (!report_cfg_conflict_in(
                       method_decls, "method", function_cfg_key(*method),
                       method->location(), annotations.cfg_guarded,
                       annotations.predicates, method->name())) {
          methods.push_back(std::move(method));
        }
      } else {
        error_at(peek(), diag::kExpectedToken,
                 "expected a method signature or 'type' declaration in the interface "
                 "body, found " + describe_token(peek()));
        synchronize();
      }
    }
    if (position_ == before) advance();
  }
  expect(TokenKind::RBrace, "to close the interface body");
  return make_unique<InterfaceDecl>(name.text, std::move(methods),
                                    interface_tok.location, visibility,
                                    std::move(type_parameters),
                                    std::move(associated_types),
                                    std::move(superinterfaces));
}

// `impl Shape for Circle { ... }`: one type's implementation of one interface.
// The body holds methods only; state belongs to the type, not to the impl.
unique_ptr<ImplDecl> Parser::parse_impl(Visibility visibility, Program& program) {
  const Token impl_tok = advance();  // 'impl'
  // `impl<T, U> ...`: the parameters the block introduces are its own, and each
  // method is written against the target's type variables until a concrete
  // instantiation substitutes them.
  vector<string> type_parameters;
  if (match(TokenKind::Less)) {
    while (true) {
      if (!check(TokenKind::Identifier)) {
        error_at(peek(), diag::kExpectedToken,
                 "expected a type parameter name in the impl type parameter "
                 "list, found " + describe_token(peek()));
        break;
      }
      type_parameters.push_back(advance().text);
      if (!match(TokenKind::Comma)) break;
    }
    expect(TokenKind::Greater, "to close the impl type parameter list");
  }
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kExpectedToken, "expected an interface name after 'impl'");
    synchronize();
    return nullptr;
  }
  const Token interface_name = advance();
  // `impl Into<int> for Meters`: the interface's own type arguments. Each
  // distinct list names a distinct interface, so the block is checked against
  // the monomorphized declaration, not the template.
  vector<Type> interface_arguments;
  if (check(TokenKind::Less)) interface_arguments = parse_generic_type_arguments();
  const std::string interface_instance =
      interface_arguments.empty()
          ? interface_name.text
          : Type::generic_type(interface_name.text, interface_arguments).struct_name();
  if (!match(TokenKind::KwFor)) {
    error_at(peek(), diag::kExpectedToken,
             "expected 'for' after 'impl " + interface_name.text + "'");
    synchronize();
    return nullptr;
  }
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kExpectedToken,
             "expected the implementing type name after 'impl ... for', found " +
                 describe_token(peek()));
    synchronize();
    return nullptr;
  }
  const Token target_name = advance();
  vector<Type> target_arguments;
  if (check(TokenKind::Less)) target_arguments = parse_generic_type_arguments();
  if (type_parameters.empty() != target_arguments.empty()) {
    error_at(target_name, diag::kExpectedToken,
             type_parameters.empty()
                 ? "'" + target_name.text +
                       "' is a generic type; the impl block has to name its type "
                       "parameters: 'impl<T> " + interface_name.text + " for " +
                       target_name.text + "<T>'"
                 : "'impl<...> " + interface_name.text + " for " +
                       target_name.text +
                       "' names type parameters the target does not use");
  }
  vector<TypeBound> bounds = parse_where_clause();
  if (!check(TokenKind::LBrace)) {
    error_at(peek(), diag::kExpectedToken, "to open the impl body, found " +
                                               describe_token(peek()));
    synchronize();
    return nullptr;
  }
  advance();  // '{'
  vector<unique_ptr<FunctionDecl>> methods;
  vector<AssociatedTypeBinding> associated_bindings;
  unordered_map<string, CfgDeclarationRecord> assoc_decls;
  unordered_map<string, CfgDeclarationRecord> method_decls;
  while (!check(TokenKind::RBrace) && !check(TokenKind::EndOfFile)) {
    const size_t before = position_;
    MemberAnnotations annotations;
    annotations.visibility = Visibility::Public;
    if (!parse_member_annotations(annotations, /*allow_visibility=*/false,
                                  /*allow_static=*/false, "impl")) {
      annotations.cfg_active = false;
    }
    if (check(TokenKind::KwType)) {
      if (annotations.has_requires_annotation) {
        error_at(peek(), diag::kExpectedToken,
                 "expected a function declaration after '@requires(...)'");
      }
      if (annotations.has_resource_annotation()) {
        error_at(peek(), diag::kExpectedToken,
                 "expected a method declaration after resource annotation");
      }
      const Token type_token = advance();  // 'type'
      if (!check(TokenKind::Identifier)) {
        error_at(peek(), diag::kExpectedToken,
                 "expected an associated type name after 'type' in the impl body");
        while (!check(TokenKind::Semicolon) && !check(TokenKind::RBrace) &&
               !check(TokenKind::EndOfFile))
          advance();
        if (check(TokenKind::Semicolon)) advance();
      } else {
        const Token member = advance();
        if (!match(TokenKind::Equal)) {
          error_at(peek(), diag::kExpectedToken,
                   "expected '=' after 'type " + member.text +
                       "' in the impl body");
          while (!check(TokenKind::Semicolon) && !check(TokenKind::RBrace) &&
                 !check(TokenKind::EndOfFile))
            advance();
          if (check(TokenKind::Semicolon)) advance();
        } else {
          Type binding_type = parse_type_annotation();
          expect(TokenKind::Semicolon,
                 "after the associated type binding 'type " + member.text + "'");
          if (!annotations.cfg_active) {
            record_excluded_declaration(program, "associated type",
                                        target_name.text + "." + member.text,
                                        type_token.location,
                                        annotations.predicates);
          } else if (!report_cfg_conflict_in(assoc_decls, "associated type",
                                             member.text, type_token.location,
                                             annotations.cfg_guarded,
                                             annotations.predicates)) {
            associated_bindings.push_back(AssociatedTypeBinding{
                member.text, std::move(binding_type), type_token.location});
          }
        }
      }
    } else {
      unique_ptr<FunctionDecl> method =
          parse_function(Visibility::Public, /*external=*/false,
                         /*prototype=*/false, /*member=*/true);
      if (method) {
        if (annotations.has_requires_annotation) {
          method->set_requires_capabilities(annotations.requires_capabilities,
                                            annotations.requires_location);
        }
        for (ResourceBudgetAnnotation& budget : annotations.resource_budgets) {
          method->add_resource_budget(std::move(budget));
        }
        if (annotations.has_deadline_annotation) {
          method->set_deadline_annotation(annotations.deadline_annotation);
        }
        for (LockOrderAnnotation& order : annotations.lock_orders) {
          method->add_lock_order(std::move(order));
        }
        if (!annotations.cfg_active) {
          record_excluded_declaration(program, "method",
                                      target_name.text + "." + method->name(),
                                      method->location(),
                                      annotations.predicates);
        } else if (!report_cfg_conflict_in(
                       method_decls, "method", function_cfg_key(*method),
                       method->location(), annotations.cfg_guarded,
                       annotations.predicates, method->name())) {
          methods.push_back(move(method));
        }
      } else {
        error_at(peek(), diag::kExpectedToken,
                 "expected a method body or associated type binding in the impl "
                 "block, found " + describe_token(peek()));
        synchronize();
      }
    }
    if (position_ == before) advance();
  }
  expect(TokenKind::RBrace, "to close the impl body");
  return make_unique<ImplDecl>(interface_instance, target_name.text,
                               move(methods), impl_tok.location, visibility,
                               move(type_parameters), move(target_arguments),
                               move(interface_arguments), move(bounds),
                               move(associated_bindings));
}

// `do { ... } while (cond);`: the body runs once before the condition is read.
StmtPtr Parser::parse_stream_for() {
  const Token await_token = advance();
  advance();  // `for`
  const bool parenthesised = match(TokenKind::LParen);
  Token item;
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kExpectedToken,
             "'await for' expects the name of the element binding");
    item = peek();
  } else {
    item = advance();
  }
  if (!(check(TokenKind::Identifier) && peek().text == "in")) {
    error_at(peek(), diag::kExpectedToken,
             "'await for' expects 'in' after the element binding");
  } else {
    advance();
  }
  // The operand must be a name: the expansion reads it more than once.
  Token stream;
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kExpectedToken,
             "'await for' expects a stream variable after 'in'");
    stream = peek();
  } else {
    stream = advance();
    if (check(TokenKind::Dot)) {
      error_at(peek(), diag::kUnexpectedToken,
               "'await for' iterates a stream variable; bind the stream to a "
               "local first");
    }
  }
  if (parenthesised) expect(TokenKind::RParen, "')' after the stream name");
  auto body = parse_block();
  return make_unique<StreamForStmt>(await_token.location, item.text,
                                    item.location, stream.text, move(body));
}

StmtPtr Parser::parse_with_timeout() {
  const Token keyword = advance();  // `with_timeout`
  expect(TokenKind::LParen, "'(' after 'with_timeout'");
  ExprPtr duration = parse_expression();
  expect(TokenKind::RParen, "')' after the timeout");
  auto body = parse_block();
  auto statement =
      make_unique<TimeoutStmt>(keyword.location, move(duration), move(body));
  return statement;
}

StmtPtr Parser::parse_do_while() {
  const Token do_tok = advance();  // 'do'
  if (!check(TokenKind::LBrace)) {
    error_at(peek(), diag::kExpectedToken, "expected '{' to start the 'do' body");
    synchronize();
    return nullptr;
  }
  auto body = parse_block();
  if (!check(TokenKind::KwWhile)) {
    error_at(peek(), diag::kExpectedToken, "expected 'while' after the 'do' body");
    synchronize();
    return nullptr;
  }
  advance();  // 'while'
  expect(TokenKind::LParen, "after 'while'");
  ExprPtr condition = parse_expression();
  expect(TokenKind::RParen, "after the 'do/while' condition");
  expect(TokenKind::Semicolon, "after the 'do/while' statement");
  return make_unique<DoWhileStmt>(do_tok.location, move(body), move(condition));
}

StmtPtr Parser::parse_goto() {
  const Token goto_tok = advance();  // 'goto'
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kExpectedToken,
             "expected a label name after 'goto', found " + describe_token(peek()));
    synchronize();
    return nullptr;
  }
  const Token label = advance();
  expect(TokenKind::Semicolon, "after the goto label");
  return make_unique<GotoStmt>(goto_tok.location, label.text);
}

// `label: statement`: the label names the statement, which runs in place.
StmtPtr Parser::parse_label() {
  const Token label = advance();  // name
  advance();                      // ':'
  const Token& next = peek();
  if (next.kind == TokenKind::RBrace || next.kind == TokenKind::EndOfFile) {
    error_at(next, diag::kExpectedToken,
             "a label must be followed by the statement it names, found " +
                 describe_token(next));
    return nullptr;
  }
  StmtPtr body = parse_statement();
  if (!body) return nullptr;
  return make_unique<LabelStmt>(label.location, label.text, move(body));
}

unique_ptr<FunctionDecl> Parser::parse_function(Visibility visibility, bool external,
                                               bool prototype, bool member,
                                               bool comptime, bool allow_body) {
  if (external) advance();  // 'extern'
  CallingConvention calling_convention = CallingConvention::Default;
  bool has_explicit_cc = false;
  auto consume_cc_modifier = [&]() -> bool {
    if (!external || !check(TokenKind::Identifier)) return false;
    CallingConvention parsed = CallingConvention::Default;
    const std::string& text = peek().text;
    if (text == "__cdecl") parsed = CallingConvention::Cdecl;
    else if (text == "__stdcall") parsed = CallingConvention::StdCall;
    else if (text == "__fastcall") parsed = CallingConvention::FastCall;
    else if (text == "__win64") parsed = CallingConvention::Win64;
    else if (text == "__sysv64") parsed = CallingConvention::SysV64;
    else if (text == "__vectorcall") parsed = CallingConvention::VectorCall;
    else return false;
    const Token mod = advance();
    if (has_explicit_cc) {
      error_at(mod, diag::kTypeMismatch,
               "duplicate calling convention annotation '" + mod.text +
                   "' on an extern declaration");
    } else {
      calling_convention = parsed;
      has_explicit_cc = true;
    }
    return true;
  };
  // `extern "C"` (or `extern "stdcall"`, `extern "cdecl"`, `extern "system"`,
  // `extern "fastcall"`, `extern "win64"`, `extern "sysv64"`, `extern "vectorcall"`),
  // optionally refined by a C-style calling convention modifier (`__stdcall`,
  // `__cdecl`, `__fastcall`, `__win64`, `__sysv64`, `__vectorcall`).
  if (external && check(TokenKind::StringLiteral)) {
    const Token abi = advance();
    if (abi.string_value == "C") {
      // Base C ABI; may be further refined by a trailing `__stdcall` / `__cdecl`.
    } else if (abi.string_value == "cdecl") {
      calling_convention = CallingConvention::Cdecl;
      has_explicit_cc = true;
    } else if (abi.string_value == "stdcall" || abi.string_value == "system") {
      calling_convention = CallingConvention::StdCall;
      has_explicit_cc = true;
    } else if (abi.string_value == "fastcall") {
      calling_convention = CallingConvention::FastCall;
      has_explicit_cc = true;
    } else if (abi.string_value == "win64") {
      calling_convention = CallingConvention::Win64;
      has_explicit_cc = true;
    } else if (abi.string_value == "sysv64") {
      calling_convention = CallingConvention::SysV64;
      has_explicit_cc = true;
    } else if (abi.string_value == "vectorcall") {
      calling_convention = CallingConvention::VectorCall;
      has_explicit_cc = true;
    } else {
      error_at(abi, diag::kTypeMismatch,
               "unsupported ABI '" + abi.string_value +
                   "' on an extern declaration; supported ABIs are \"C\", "
                   "\"cdecl\", \"stdcall\", \"system\", \"fastcall\", "
                   "\"win64\", \"sysv64\", and \"vectorcall\"");
    }
  }
  while (consume_cc_modifier()) {}
  // `async int function name(...)`: the keyword qualifies the declaration, while
  // the return type stays the value the body produces.
  bool is_async = match(TokenKind::KwAsync);
  // Copy the token: parsing the return type can split a `>>` and reallocate
  // the token vector, which would leave a reference dangling.
  const Token type_token = peek();
  bool returns_shared = false;
  bool returns_mutable_borrow = false;
  std::string return_resource_domain;
  std::string return_borrow_parameter;
  if (check(TokenKind::Identifier) && peek().text == "shared") {
    advance();
    returns_shared = true;
  } else if (check(TokenKind::Identifier) && peek().text == "borrow") {
    advance();
    if (check(TokenKind::Identifier) && peek().text == "mut") {
      advance();
      returns_mutable_borrow = true;
    }
    if (check(TokenKind::Identifier))
      return_borrow_parameter = advance().text;
    else
      error_at(peek(), diag::kExpectedToken,
               "expected the source parameter name after 'borrow'");
  } else if (check(TokenKind::Identifier) && peek().text == "owned") {
    // `owned ptr T` with no resource domain is a type in its own right, so it is
    // left to parse_type_annotation, which builds the owned pointer. Only the
    // resource spelling `owned file ptr T` needs the qualifier read here.
    if (peek(1).text != "ptr") {
      advance();
      if (check(TokenKind::Identifier) &&
          (peek().text == "file" || peek().text == "socket" ||
           peek().text == "mutex" || peek().text == "mapping" ||
           peek().text == "secure")) {
        return_resource_domain = advance().text;
      } else {
        error_at(peek(), diag::kExpectedToken,
                 "expected file, socket, mutex, mapping, or secure after 'owned'");
      }
    }
  }
  Type return_type = Type::void_type();
  Token name_token;
  // `function name(...) -> Type` writes the name first and the return type
  // after the parameters; `Type function name(...)` keeps the language-wide
  // order. Both spell one method, so both are read here.
  const bool return_after_parameters = member && check(TokenKind::KwFunction);
  if (return_after_parameters) {
    expect(TokenKind::KwFunction, "to start the method");
    if (!check(TokenKind::Identifier)) {
      error_at(peek(), diag::kExpectedToken,
               "expected a method name after 'function', found " +
                   describe_token(peek()));
      synchronize();
      return nullptr;
    }
    name_token = advance();
  } else {
    return_type = parse_type_annotation();
    while (consume_cc_modifier()) {}
    expect(TokenKind::KwFunction, "after the return type");
    while (consume_cc_modifier()) {}
    if (!check(TokenKind::Identifier) && !check(TokenKind::KwVar)) {
      error_at(peek(), diag::kExpectedToken,
               "expected a function name after 'function', found " +
                   describe_token(peek()));
      synchronize();
      return nullptr;
    }
    name_token = advance();
  }

  // `function max<T, U>(...)` or `function buffer<T, const N: int>(...)`: a
  // generic declaration names its type and compile-time value parameters
  // between the function name and the parameter list.
  vector<string> type_parameters;
  vector<GenericValueParameter> value_parameters;
  vector<bool> generic_parameter_order;
  parse_function_generic_parameters(type_parameters, value_parameters,
                                    generic_parameter_order);
  if (member && !value_parameters.empty()) {
    error_at(name_token, diag::kTypeMismatch,
             "compile-time value parameters are not supported on methods yet");
  }
  // The coroutine machine is built before Sema sees the declaration, and its
  // frame cannot hold a value whose layout depends on a call-site type argument.
  // Refuse the combination here so the desugaring never invents a machine for it.
  if (is_async && (!type_parameters.empty() || !value_parameters.empty())) {
    error_at(name_token, diag::kTypeMismatch,
             std::string(member ? "a generic method" : "a generic function") +
                 " cannot be 'async' yet: the coroutine frame is laid out "
                 "before the type arguments of a call are known");
    is_async = false;
  }

  vector<Parameter> parameters;
  bool variadic = false;
  if (expect(TokenKind::LParen, "after the function name").kind == TokenKind::LParen) {
    while (!check(TokenKind::RParen) && !check(TokenKind::EndOfFile)) {
      // `...` closes the declared prefix: every argument past it is the call
      // site's, with the type and the C promotion that argument has.
      if (check(TokenKind::DotDotDot)) {
        advance();
        variadic = true;
        break;
      }
        // `out` marks a parameter the callee writes through. It is read here, at
        // the only place a declaration can say it, and carried on the parameter
        // so Sema can require the caller's binding to be mutable.
        bool out_parameter = false;
        if (check(TokenKind::Identifier) && peek().text == "out" &&
            (is_type_keyword(peek(1).kind) || peek(1).kind == TokenKind::Identifier)) {
          advance();
          out_parameter = true;
        }
        // Copy the token: a nested generic parameter type can split `>>` and
        // reallocate the token vector before this location is read.
        const Token parameter_type_token = peek();
        bool borrowed = false;
        bool mutable_borrow = false;
        bool shared = false;
        std::string resource_domain;
        if (check(TokenKind::Identifier) && peek().text == "borrow") {
          advance();
          borrowed = true;
          if (check(TokenKind::Identifier) && peek().text == "mut") {
            advance();
            mutable_borrow = true;
          }
          if (check(TokenKind::Identifier) &&
              (peek().text == "file" || peek().text == "socket" ||
               peek().text == "mutex" || peek().text == "mapping" ||
               peek().text == "secure")) {
            resource_domain = advance().text;
          }
        } else if (check(TokenKind::Identifier) && peek().text == "shared") {
          advance();
          shared = true;
        } else if (check(TokenKind::Identifier) && peek().text == "owned") {
          // `owned ptr T` without a domain is a complete type; leaving it for
          // parse_type_annotation keeps the owned pointer type rather than a
          // bare pointer with a missing qualifier.
          if (peek(1).text != "ptr") {
            advance();
            if (check(TokenKind::Identifier) &&
                (peek().text == "file" || peek().text == "socket" ||
                 peek().text == "mutex" || peek().text == "mapping" ||
                 peek().text == "secure")) {
              resource_domain = advance().text;
            } else {
              error_at(peek(), diag::kExpectedToken,
                       "expected file, socket, mutex, mapping, or secure after 'owned'");
            }
          }
        }
        const Type parameter_type = parse_type_annotation();
        if (!check(TokenKind::Identifier)) {
          error_at(peek(), diag::kExpectedToken,
                   "expected a parameter name, found " + describe_token(peek()));
          synchronize();
          return nullptr;
        }
        const Token parameter_name = advance();
        parameters.push_back(
            Parameter{parameter_name.text, parameter_type, parameter_type_token.location,
                      borrowed, mutable_borrow, shared, resource_domain, out_parameter});
      if (!match(TokenKind::Comma)) break;
    }
    expect(TokenKind::RParen, "after the parameter list");
  }
  // A method's return type follows its parameter list: `function drop()` is a
  // method that returns nothing.
  if (return_after_parameters && match(TokenKind::Arrow))
    return_type = parse_type_annotation();
  // A variadic tail has no Nirqoba body to bind its arguments: only a C symbol
  // receives one, because only C defines what the caller passes after the prefix.
  if (variadic && !external) {
    error_at(name_token, diag::kTypeMismatch,
             "a variadic parameter list is only allowed on an 'extern' declaration");
  }
  if (variadic && external &&
      (calling_convention == CallingConvention::StdCall ||
       calling_convention == CallingConvention::FastCall ||
       calling_convention == CallingConvention::VectorCall)) {
    error_at(name_token, diag::kTypeMismatch,
             std::string("calling convention '") +
                 calling_convention_name(calling_convention) +
                 "' cannot be used with a variadic extern declaration; use '__cdecl' or default \"C\"");
  }

  // The bounds a generic declaration puts on its type parameters. They are part
  // of the signature: a call site is only monomorphized for a type that satisfies
  // them, so the constraint has to be read before the body is.
  vector<TypeBound> bounds = parse_where_clause();

  // A foreign declaration describes a C ABI and has no body: the symbol is
  // resolved at link time, so the declaration ends at the parameter list. A trait
  // or interface member without a body is a signature for the same reason and
  // stops in the same place; an interface member may also carry a default body.
  const bool has_interface_default = prototype && allow_body && check(TokenKind::LBrace);
  if (external || (prototype && !has_interface_default)) {
    if (!check(TokenKind::Semicolon)) {
      error_at(peek(), diag::kExpectedToken,
               std::string("expected ';' after ") +
                   (external ? "an extern declaration" : "a method signature") + ", found " +
                   describe_token(peek()));
      // Consume the body the declaration is not allowed to have, so one mistake
      // does not turn into a cascade of errors reported from inside it.
      if (check(TokenKind::LBrace)) {
        parse_block();
        return nullptr;
      }
      synchronize();
      return nullptr;
    }
    advance();  // ';'
    auto prototype_decl = make_unique<FunctionDecl>(
        return_type, name_token.text, move(parameters), /*body=*/nullptr,
        type_token.location.is_valid() ? type_token.location : name_token.location,
        visibility, returns_shared, return_resource_domain,
        return_borrow_parameter, returns_mutable_borrow, /*is_external=*/external,
        move(type_parameters), move(bounds), variadic, calling_convention,
        move(value_parameters), move(generic_parameter_order));
    prototype_decl->set_comptime(comptime);
    return prototype_decl;
  }

  if (!check(TokenKind::LBrace)) {
    error_at(peek(), diag::kExpectedToken,
             "expected '{' to start the function body, found " + describe_token(peek()));
    synchronize();
    return nullptr;
  }
  const size_t saved_value_parameter_scope = active_value_parameters_.size();
  for (const GenericValueParameter& parameter : value_parameters)
    active_value_parameters_.push_back(parameter.name);
  auto body = parse_block();
  active_value_parameters_.resize(saved_value_parameter_scope);
  if (!body) return nullptr;
  if (!return_borrow_parameter.empty() &&
      !(member && return_borrow_parameter == "self")) {
    const auto source = std::find_if(
        parameters.begin(), parameters.end(), [&](const Parameter& parameter) {
          return parameter.name == return_borrow_parameter;
        });
    if (source == parameters.end()) {
      error_at(name_token, diag::kTypeMismatch,
               "borrow return source must name a function parameter");
    } else if (!source->borrowed) {
      error_at(name_token, diag::kTypeMismatch,
               "borrow return source parameter must be declared borrowed");
    } else if (returns_mutable_borrow && !source->mutable_borrow) {
      error_at(name_token, diag::kTypeMismatch,
               "mutable borrow return requires a mutable borrowed source parameter");
    }
  }
  auto declaration = make_unique<FunctionDecl>(
      return_type, name_token.text, move(parameters), move(body),
      type_token.location.is_valid() ? type_token.location : name_token.location,
      visibility, returns_shared, return_resource_domain, return_borrow_parameter,
      returns_mutable_borrow, /*is_external=*/false, move(type_parameters),
      move(bounds), /*variadic=*/false, CallingConvention::Default,
      move(value_parameters), move(generic_parameter_order));
  declaration->set_async(is_async);
  declaration->set_comptime(comptime);
  return declaration;
}

Type Parser::parse_type_annotation() {
  if (at_parse_depth_limit()) {
    report_parse_depth_limit();
    return Type::error();
  }
  DepthGuard depth_guard(*this);
  Type base_type = Type::error();
  // `ptr T` is the documented pointer spelling (§8.1) and introduces exactly one
  // level of indirection, so `ptr ptr int` is `int**`. Both spellings produce the
  // same Type, which keeps existing `T*` sources working while new code can use
  // the specification's form. The recursion consumes the complete inner type,
  // including its array suffixes, so `ptr int[4]` is a pointer to an array.
  if (check(TokenKind::Identifier) && peek().text == "readonly" &&
      (is_type_keyword(peek(1).kind) || peek(1).kind == TokenKind::Identifier ||
       peek(1).kind == TokenKind::LParen || peek(1).kind == TokenKind::KwFn)) {
    // `readonly T&`: a zero-copy read-only borrow type. It lowers to a pointer to
    // T, but Sema records it as an explicit immutable borrow and forbids writes
    // through it. Nested `readonly` forms are rejected by the borrow rules.
    const Token keyword = advance();
    Type inner = parse_type_annotation();
    if (!match(TokenKind::Amp)) {
      error_at(keyword, diag::kExpectedToken,
               "expected '&' after the readonly reference type");
      base_type = Type::error();
    } else {
      if (inner.is_void() || inner.is_readonly_reference()) {
        error_at(keyword, diag::kTypeMismatch,
                 "readonly reference requires a plain value type");
        base_type = Type::error();
      } else {
        base_type = Type::readonly_reference_type(inner);
      }
    }
  } else if (check(TokenKind::Identifier) && peek().text == "ptr" &&
      peek(1).kind == TokenKind::KwFunction) {
    advance();  // 'ptr'
    advance();  // 'function'
    base_type = Type::pointer_type(Type::any_function_type());
  } else if (check(TokenKind::Identifier) && peek().text == "shared" &&
             peek(1).text == "ptr") {
    advance();  // 'shared'
    advance();  // 'ptr'
    base_type = Type::shared_pointer_type(parse_type_annotation());
  } else if (check(TokenKind::Identifier) && peek().text == "owned" &&
             (peek(1).text == "ptr" ||
              ((peek(1).text == "file" || peek(1).text == "socket" ||
                peek(1).text == "mutex" || peek(1).text == "mapping" ||
                peek(1).text == "secure") &&
               peek(2).text == "ptr"))) {
    advance();  // 'owned'
    string domain;
    if (peek().text != "ptr") domain = advance().text;
    advance();  // 'ptr'
    Type pointee = parse_type_annotation();
    base_type = domain.empty() ? Type::owned_pointer_type(pointee)
                               : Type::owned_pointer_type(pointee, domain);
  } else if (check(TokenKind::Identifier) && peek().text == "ptr" &&
      (is_type_keyword(peek(1).kind) || peek(1).kind == TokenKind::Identifier ||
       peek(1).kind == TokenKind::LParen || peek(1).kind == TokenKind::KwFn)) {
    advance();  // 'ptr'
    base_type = Type::pointer_type(parse_type_annotation());
  } else if (check(TokenKind::KwFn)) {
    advance();  // 'fn'
    expect(TokenKind::LParen, "after 'fn' in function type");
    vector<Type> param_types;
    if (!check(TokenKind::RParen)) {
      do {
        if (check(TokenKind::RParen)) break;
        param_types.push_back(parse_type_annotation());
      } while (match(TokenKind::Comma));
    }
    expect(TokenKind::RParen, "to close function type parameter list");
    Type ret_type = Type::void_type();
    if (match(TokenKind::Arrow)) {
      ret_type = parse_type_annotation();
    }
    base_type = Type::function_type(move(param_types), ret_type);
  } else
  if (check(TokenKind::Identifier) && peek().text == "managed" &&
      peek(1).kind == TokenKind::Less) {
    advance();
    advance();
    Type managed_type = parse_type_annotation();
    expect(TokenKind::Greater, "after the managed type");
    base_type = Type::managed_pointer_type(managed_type);
  } else if (check(TokenKind::Identifier) && peek().text == "dynamic_array" &&
             peek(1).kind == TokenKind::Less) {
    const Token open_token = advance();
    advance();
    Type element_type = parse_type_annotation();
    expect(TokenKind::Greater, "after the dynamic array element type");
    // The barrier this phase establishes: element teardown does not exist yet, so
    // a container of owned elements would leak every element at scope exit. The
    // rule is stated here, where the element type is still in hand.
    if (element_type.is_owned_string() || element_type.is_owned_array() ||
        element_type.is_soa()) {
      error_at(open_token, kUnknownType,
               "dynamic arrays cannot hold owned elements yet; the element "
               "teardown loop is not implemented");
    }
    base_type = Type::dynamic_array_type(element_type);
  } else if (check(TokenKind::Identifier) && peek().text == "owned_array" &&
             peek(1).kind == TokenKind::Less) {
    advance();
    advance();
    Type element_type = parse_type_annotation();
    expect(TokenKind::Greater, "after the owned array element type");
    base_type = Type::owned_array_type(element_type);
  } else if (check(TokenKind::Identifier) && peek().text == "soa" &&
             peek(1).kind == TokenKind::Less) {
    const Token soa_token = advance();
    advance();
    Type element_type = parse_type_annotation();
    expect(TokenKind::Greater, "after the soa element type");
    // The element must name a struct: the field set *is* the type's shape, so a
    // scalar element is a mistake rather than something to lower.
    if (!element_type.is_struct()) {
      error_at(soa_token, kSoaNotReady,
               "soa<T> requires a struct type, found " + element_type.to_string());
    }
    base_type = Type::soa_type(element_type);
  } else if (check(TokenKind::Identifier) && peek().text == "owned_ptr" &&
             peek(1).kind == TokenKind::Less) {
    advance();
    advance();
    Type element_type = parse_type_annotation();
    expect(TokenKind::Greater, "after the owned pointer element type");
    base_type = Type::owned_pointer_type(element_type);
  } else if (check(TokenKind::Identifier) && peek().text == "array_view" &&
             peek(1).kind == TokenKind::Less) {
    advance();
    advance();
    Type element_type = parse_type_annotation();
    expect(TokenKind::Greater, "after the array view element type");
    base_type = Type::array_view_type(element_type);
  } else if (check(TokenKind::Identifier) && peek().text == "Channel" &&
             peek(1).kind == TokenKind::Less) {
    advance();
    advance();
    Type element_type = parse_type_annotation();
    expect(TokenKind::Greater, "after the channel message type");
    base_type = Type::channel_type(element_type);
  } else if (check(TokenKind::Identifier) && peek().text == "Stream" &&
             peek(1).kind == TokenKind::Less) {
    advance();
    advance();
    Type element_type = parse_type_annotation();
    expect(TokenKind::Greater, "after the stream element type");
    base_type = Type::stream_type(element_type);
  } else if (check(TokenKind::Identifier) && peek().text == "Task" &&
             peek(1).kind == TokenKind::Less) {
    advance();
    advance();
    Type element_type = parse_type_annotation();
    expect(TokenKind::Greater, "after the Task result type");
    base_type = Type::task_type(element_type);
  } else if (is_type_keyword(peek().kind)) {
    const Token token = advance();
    base_type = parse_type_name(token.text);
  } else if (check(TokenKind::Identifier)) {
    const Token token = advance();
    // A struct declared in another module is named `module.Type` (Phase 5).
    // The qualified spelling is kept verbatim in the type so semantic analysis
    // and the TIR keep one name for the type across modules.
    string name = token.text;
    while (check(TokenKind::Dot)) {
      advance();
      if (!check(TokenKind::Identifier)) {
        error_at(peek(), kUnknownType,
                 "expected a type name after '.' in qualified type");
        break;
      }
      name += "." + advance().text;
    }
    // §17.4: a qualified builtin type or user generic type keeps its type
    // arguments (`memory.owned_array<int>`, `Box<int>`, `Result<T, E>`,
    // `Option<Box<int>>`). Builtins with `memory.` prefix preserve direct
    // mapping when single-argument; all other parameterized names preserve
    // their generic base and arguments for Sema instantiation / Result lookup.
    // `T::Item` or `Container::Item`: an associated-type projection. The owner
    // stays in the type until Sema resolves the implementation binding.
    if (check(TokenKind::ColonColon)) {
      advance();  // '::'
      if (!check(TokenKind::Identifier)) {
        error_at(peek(), kUnknownType,
                 "expected an associated type name after '::'");
        base_type = Type::error();
      } else {
        const Token member = advance();
        base_type = Type::associated_type(name, member.text);
      }
    } else if (check(TokenKind::Less)) {
      const Token open = advance();  // '<'
      vector<Type> type_args;
      if (!check(TokenKind::Greater) && !check(TokenKind::GreaterGreater)) {
        do {
          if (check(TokenKind::Greater) || check(TokenKind::GreaterGreater)) break;
          type_args.push_back(parse_type_annotation());
        } while (match(TokenKind::Comma));
      }
      expect(TokenKind::Greater, "after the generic type argument");
      std::string bare = name;
      const bool has_memory_prefix = bare.rfind("memory.", 0) == 0;
      if (has_memory_prefix) bare = bare.substr(std::string("memory.").size());
      if (has_memory_prefix && type_args.size() == 1) {
        const Type& argument = type_args[0];
        if (bare == "owned_array") base_type = Type::owned_array_type(argument);
        else if (bare == "soa") base_type = Type::soa_type(argument);
        else if (bare == "owned_ptr") base_type = Type::owned_pointer_type(argument);
        else if (bare == "array_view") base_type = Type::array_view_type(argument);
        else if (bare == "dynamic_array") base_type = Type::dynamic_array_type(argument);
        else if (bare == "Task") base_type = Type::task_type(argument);
        else if (bare == "Channel") base_type = Type::channel_type(argument);
        else if (bare == "Stream") base_type = Type::stream_type(argument);
        else if (bare == "managed") base_type = Type::managed_pointer_type(argument);
        else {
          error_at(open, kUnknownType,
                   "unsupported qualified generic type '" + name + "'");
          base_type = Type::error();
        }
      } else if (type_args.empty()) {
        error_at(open, kUnknownType,
                 "generic type '" + name + "' requires at least one type argument");
        base_type = Type::error();
      } else {
        base_type = Type::generic_type(name, move(type_args));
      }
    } else if (name == "Semaphore") {
      base_type = Type::async_semaphore_type();
    } else if (name == "Mutex") {
      // The coroutine-safe lock is a runtime handle with no fields to resolve,
      // so its spelling is a keyword rather than a struct reference.
      base_type = Type::async_mutex_type();
    } else if (const auto alias = type_aliases_.find(name);
               alias != type_aliases_.end()) {
      // An alias is transparent: the annotation becomes the target itself, so
      // type checking, generic bounds and monomorphization never see the name.
      base_type = alias->second;
    } else {
      base_type = Type::struct_type(name);
    }
    // `Box<T>::Item`: the generic instance spelled the owner.
    if (base_type.is_valid() && check(TokenKind::ColonColon)) {
      advance();  // '::'
      if (!check(TokenKind::Identifier)) {
        error_at(peek(), kUnknownType,
                 "expected an associated type name after '::'");
        base_type = Type::error();
      } else {
        const string member = advance().text;
        const string owner =
            base_type.is_struct() ? base_type.struct_name() : name;
        base_type = Type::associated_type(owner, member);
      }
    }
  } else if (match(TokenKind::LParen)) {
    vector<Type> tuple_elements;
    if (!check(TokenKind::RParen)) {
      do {
        tuple_elements.push_back(parse_type_annotation());
      } while (match(TokenKind::Comma));
    }
    expect(TokenKind::RParen, "to close tuple type");
    base_type = Type::tuple_type(move(tuple_elements));
  } else {
    error_at(peek(), kUnknownType, "expected a type, found " + describe_token(peek()));
    advance();
    return Type::error();
  }

  // Parse any array suffixes: `[N]` or `[]`. Suffixes nest left to right, so
  // `int[2][3]` is two rows of three: the first suffix is the outermost
  // dimension. Building innermost-last keeps that reading and matches how an
  // array literal infers its type.
  struct ArraySuffix {
    bool dynamic;
    size_t length;
    string symbol;
  };
  vector<ArraySuffix> suffixes;
  while (match(TokenKind::LBracket)) {
    if (check(TokenKind::IntegerLiteral)) {
      const Token len_tok = advance();
      expect(TokenKind::RBracket, "to close array type");
      suffixes.push_back(
          ArraySuffix{false, static_cast<size_t>(len_tok.integer_value), {}});
    } else if (check(TokenKind::Identifier)) {
      const Token symbol = advance();
      expect(TokenKind::RBracket, "to close symbolic array type");
      suffixes.push_back(ArraySuffix{false, 0, symbol.text});
    } else {
      expect(TokenKind::RBracket, "to close dynamic array type");
      suffixes.push_back(ArraySuffix{true, 0, {}});
    }
  }
  for (auto suffix = suffixes.rbegin(); suffix != suffixes.rend(); ++suffix) {
    if (suffix->dynamic)
      base_type = Type::dynamic_array_type(base_type);
    else if (!suffix->symbol.empty())
      base_type = Type::symbolic_array_type(base_type, suffix->symbol);
    else
      base_type = Type::array_type(base_type, suffix->length);
  }
  while (check(TokenKind::Star)) {
    // In an expression cast `x as int * 2` the star is multiplication, not a
    // legacy `T*` suffix: only a star with no operand after it can name a
    // pointer type there.
    if (cast_type_star_is_operator_ && starts_expression_operand(peek(1).kind))
      break;
    advance();
    base_type = Type::pointer_type(base_type);
  }

  return base_type;
}
unique_ptr<BlockStmt> Parser::parse_block() {
  if (at_parse_depth_limit()) {
    report_parse_depth_limit();
    // Consume the opening brace so the caller's loop makes progress, and let
    // the body's tokens be skipped by the enclosing level.
    const Token open = advance();
    return make_unique<BlockStmt>(open.location);
  }
  DepthGuard depth_guard(*this);
  const Token open = advance();
  auto block = make_unique<BlockStmt>(open.location);
  while (!check(TokenKind::RBrace) && !check(TokenKind::EndOfFile)) {
    const size_t before = position_;
    StmtPtr statement = parse_statement();
    if (statement) {
      block->statements().push_back(move(statement));
    }
    // A nested expression that hit the parser recursion bound can hand back a
    // placeholder statement without consuming a token. Progress must not
    // depend on the statement being null, or the block loop spins on the same
    // token forever.
    if (position_ == before) advance();
  }
  expect(TokenKind::RBrace, "to close the block");
  return block;
}

StmtPtr Parser::parse_verify() {
  const Token keyword = advance();  // `verify`
  VerifyMode mode = VerifyMode::Static;
  if (check(TokenKind::Identifier) &&
      (peek().text == "runtime" || peek().text == "hybrid")) {
    mode = peek().text == "runtime" ? VerifyMode::Runtime : VerifyMode::Hybrid;
    advance();
  }
  if (!check(TokenKind::LBrace)) {
    error_at(peek(), diag::kInvalidVerifySyntax,
             "expected '{' after '" + keyword.text + "'");
    return make_unique<VerifyStmt>(keyword.location, std::vector<VerifyClause>{});
  }
  const Token open = advance();     // `{`
  std::vector<VerifyClause> clauses;
  bool saw_error = false;

  auto skip_clause = [&]() {
    int depth = 0;
    while (!check(TokenKind::EndOfFile)) {
      if (check(TokenKind::LBrace)) {
        ++depth;
      } else if (check(TokenKind::RBrace)) {
        if (depth == 0) break;
        --depth;
      } else if (check(TokenKind::Semicolon) && depth == 0) {
        advance();
        break;
      }
      advance();
    }
  };

  while (!check(TokenKind::RBrace) && !check(TokenKind::EndOfFile)) {
    bool has_clause_keyword = check(TokenKind::Identifier);
    VerifyClauseKind clause_kind = VerifyClauseKind::Assert;
    if (has_clause_keyword && peek().text == "require") {
      clause_kind = VerifyClauseKind::Require;
    } else if (has_clause_keyword && peek().text == "assert") {
      clause_kind = VerifyClauseKind::Assert;
    } else if (has_clause_keyword && peek().text == "ensure") {
      clause_kind = VerifyClauseKind::Ensure;
    } else if (has_clause_keyword && peek().text == "invariant") {
      clause_kind = VerifyClauseKind::Invariant;
    } else if (has_clause_keyword && peek().text == "reject") {
      clause_kind = VerifyClauseKind::Reject;
      // `reject runtime` / `reject hybrid` are policy forms that need a
      // runtime or hybrid engine. They are rejected as one explicit NRQ2022
      // diagnostic instead of being parsed as a condition named `runtime`.
      if (peek(1).kind == TokenKind::Identifier &&
          (peek(1).text == "runtime" || peek(1).text == "hybrid")) {
        const Token bad = advance();
        const Token mode = advance();
        error_at(mode, diag::kUnsupportedVerifyMode,
                 "'" + bad.text + " " + mode.text +
                     "' is not available in NVE 1.171-beta; rejection is "
                     "strictly static and accepts only 'reject <bool-expr>;' "
                     "clauses");
        saw_error = true;
        skip_clause();
        continue;
      }
    } else {
      has_clause_keyword = false;
    }
    if (has_clause_keyword) {
      const Token clause_keyword = advance();
      if (check(TokenKind::Semicolon)) {
        error_at(peek(), diag::kInvalidVerifySyntax,
                 "expected a condition expression after '" + clause_keyword.text + "'");
        advance();
        saw_error = true;
        continue;
      }
      const std::size_t expression_start = position_;
      const Token start_token = peek();
      const bool saved_old = allow_old_expression_;
      const bool saved_result = allow_result_expression_;
      // Parse old(...)/result inside reject clauses too so Sema can report the
      // precise context error instead of treating them as unknown identifiers.
      allow_old_expression_ = clause_kind == VerifyClauseKind::Ensure ||
                              clause_kind == VerifyClauseKind::Invariant ||
                              clause_kind == VerifyClauseKind::Reject;
      allow_result_expression_ = clause_kind == VerifyClauseKind::Ensure ||
                                 clause_kind == VerifyClauseKind::Reject;
      ExprPtr condition = parse_expression();
      allow_old_expression_ = saved_old;
      allow_result_expression_ = saved_result;
      const std::size_t expression_end = position_;
      if (!condition) {
        saw_error = true;
        skip_clause();
        if (position_ == expression_start) advance();
        continue;
      }
      const Token& end_token = previous();
      // Conditional rejection (`reject P if C` / `reject P when C`) needs a
      // runtime or hybrid policy engine. Keep the static language honest and
      // point the author at ordinary `if` control flow.
      if (clause_kind == VerifyClauseKind::Reject &&
          (peek().text == "if" || peek().text == "when")) {
        error_at(peek(), diag::kUnsupportedVerifyMode,
                 "conditional rejection with '" + peek().text +
                     "' is not available in NVE 1.171-beta; guard static "
                     "rejection with an ordinary 'if' statement instead");
        saw_error = true;
        skip_clause();
        continue;
      }
      const bool had_semicolon = check(TokenKind::Semicolon);
      if (!had_semicolon) {
        error_at(peek(), diag::kInvalidVerifySyntax,
                 "expected ';' after the verification condition");
        saw_error = true;
        skip_clause();
      } else {
        advance();
      }
      if (position_ == expression_start) advance();

      VerifyClause clause;
      clause.kind = clause_kind;
      clause.mode = mode;
      clause.location = clause_keyword.location;
      clause.condition_location = start_token.location;
      const std::size_t start_offset = start_token.location.offset;
      const std::size_t end_offset = end_token.location.offset + end_token.location.length;
      if (!source_text_.empty() && start_offset <= end_offset &&
          end_offset <= source_text_.size()) {
        clause.source_text = source_text_.substr(start_offset, end_offset - start_offset);
      } else {
        std::string joined;
        const std::size_t limit = expression_end <= tokens_.size() ? expression_end : tokens_.size();
        for (std::size_t i = expression_start; i < limit; ++i) {
          if (!joined.empty()) joined.push_back(' ');
          joined += tokens_[i].text;
        }
        clause.source_text = std::move(joined);
      }
      clause.condition = std::move(condition);
      clauses.push_back(std::move(clause));
      continue;
    }

    const bool unsupported_clause =
        check(TokenKind::Identifier) &&
        (peek().text == "assume" || peek().text == "runtime" ||
         peek().text == "hybrid" || peek().text == "forbid");
    if (unsupported_clause) {
      const Token bad = advance();
      error_at(bad, diag::kUnsupportedVerifyMode,
               "'" + bad.text +
                   "' is not available in NVE 1.171-beta as a verify clause; a "
                   "strict static verify block accepts only 'require', "
                   "'assert', 'ensure', 'invariant', and 'reject' clauses");
      saw_error = true;
      skip_clause();
      continue;
    }

    error_at(peek(), diag::kInvalidVerifySyntax,
             "a verify block may contain only 'require', 'assert', 'ensure', "
             "'invariant', and 'reject' clauses");
    saw_error = true;
    const std::size_t before = position_;
    skip_clause();
    if (position_ == before) advance();
  }

  if (!check(TokenKind::RBrace)) {
    error_at(peek(), diag::kInvalidVerifySyntax,
             "expected '}' to close the verify block");
  } else {
    advance();
  }
  if (clauses.empty() && !saw_error) {
    error_at(open, diag::kInvalidVerifySyntax,
             "a verify block must contain at least one clause ('require', "
             "'assert', 'ensure', 'invariant', or 'reject')");
  }
  auto statement = make_unique<VerifyStmt>(keyword.location, move(clauses));
  statement->set_mode(mode);
  return statement;
}

StmtPtr Parser::parse_reject() {
  const Token keyword = advance();  // `reject`
  VerifyMode mode = VerifyMode::Static;
  if (check(TokenKind::Identifier) &&
      (peek().text == "runtime" || peek().text == "hybrid")) {
    mode = peek().text == "runtime" ? VerifyMode::Runtime : VerifyMode::Hybrid;
    advance();
  }
  if (!check(TokenKind::LBrace)) {
    error_at(peek(), diag::kInvalidVerifySyntax,
             "expected '{' after '" + keyword.text + "'");
    auto empty = make_unique<VerifyStmt>(keyword.location,
                                         std::vector<VerifyClause>{});
    empty->set_standalone_reject(true);
    empty->set_mode(mode);
    return empty;
  }
  const Token open = advance();     // `{`
  std::vector<VerifyClause> clauses;
  bool saw_error = false;

  auto skip_clause = [&]() {
    int depth = 0;
    while (!check(TokenKind::EndOfFile)) {
      if (check(TokenKind::LBrace)) {
        ++depth;
      } else if (check(TokenKind::RBrace)) {
        if (depth == 0) break;
        --depth;
      } else if (check(TokenKind::Semicolon) && depth == 0) {
        advance();
        break;
      }
      advance();
    }
  };

  while (!check(TokenKind::RBrace) && !check(TokenKind::EndOfFile)) {
    if (!(check(TokenKind::Identifier) && peek().text == "forbid")) {
      error_at(peek(), diag::kInvalidVerifySyntax,
               "a reject block may contain only 'forbid <bool-expr>;' "
               "clauses");
      saw_error = true;
      const std::size_t before = position_;
      skip_clause();
      if (position_ == before) advance();
      continue;
    }
    const Token clause_keyword = advance();  // `forbid`
    if (check(TokenKind::Identifier) &&
        (peek().text == "runtime" || peek().text == "hybrid")) {
      const Token bad = advance();
      error_at(bad, diag::kUnsupportedVerifyMode,
               "'forbid " + bad.text +
                   "' is not available in NVE 1.171-beta; rejection is "
                   "strictly static");
      saw_error = true;
      skip_clause();
      continue;
    }
    if (check(TokenKind::Semicolon)) {
      error_at(peek(), diag::kInvalidVerifySyntax,
               "expected a condition expression after '" + clause_keyword.text +
                   "'");
      advance();
      saw_error = true;
      continue;
    }
    const std::size_t expression_start = position_;
    const Token start_token = peek();
    const bool saved_old = allow_old_expression_;
    const bool saved_result = allow_result_expression_;
    allow_old_expression_ = true;
    allow_result_expression_ = true;
    ExprPtr condition = parse_expression();
    allow_old_expression_ = saved_old;
    allow_result_expression_ = saved_result;
    const std::size_t expression_end = position_;
    if (!condition) {
      saw_error = true;
      skip_clause();
      if (position_ == expression_start) advance();
      continue;
    }
    const Token& end_token = previous();
    if (peek().text == "if" || peek().text == "when") {
      error_at(peek(), diag::kUnsupportedVerifyMode,
               "conditional rejection with '" + peek().text +
                   "' is not available in NVE 1.171-beta; guard static "
                   "rejection with an ordinary 'if' statement instead");
      saw_error = true;
      skip_clause();
      continue;
    }
    const bool had_semicolon = check(TokenKind::Semicolon);
    if (!had_semicolon) {
      error_at(peek(), diag::kInvalidVerifySyntax,
               "expected ';' after the forbidden-state condition");
      saw_error = true;
      skip_clause();
    } else {
      advance();
    }
    if (position_ == expression_start) advance();

    VerifyClause clause;
    clause.kind = VerifyClauseKind::Reject;
    clause.mode = mode;
    clause.location = clause_keyword.location;
    clause.condition_location = start_token.location;
    const std::size_t start_offset = start_token.location.offset;
    const std::size_t end_offset =
        end_token.location.offset + end_token.location.length;
    if (!source_text_.empty() && start_offset <= end_offset &&
        end_offset <= source_text_.size()) {
      clause.source_text =
          source_text_.substr(start_offset, end_offset - start_offset);
    } else {
      std::string joined;
      const std::size_t limit =
          expression_end <= tokens_.size() ? expression_end : tokens_.size();
      for (std::size_t i = expression_start; i < limit; ++i) {
        if (!joined.empty()) joined.push_back(' ');
        joined += tokens_[i].text;
      }
      clause.source_text = std::move(joined);
    }
    clause.condition = std::move(condition);
    clauses.push_back(std::move(clause));
  }

  if (!check(TokenKind::RBrace)) {
    error_at(peek(), diag::kInvalidVerifySyntax,
             "expected '}' to close the reject block");
  } else {
    advance();
  }
  if (clauses.empty() && !saw_error) {
    error_at(open, diag::kInvalidVerifySyntax,
             "a reject block must contain at least one 'forbid' clause");
  }
  auto statement = make_unique<VerifyStmt>(keyword.location, move(clauses));
  statement->set_standalone_reject(true);
  statement->set_mode(mode);
  return statement;
}

StmtPtr Parser::parse_statement() {
  if (at_parse_depth_limit()) {
    report_parse_depth_limit();
    // Skip one token so a block of deeply nested statements still terminates.
    advance();
    return nullptr;
  }
  DepthGuard depth_guard(*this);
  // A copy: a nested generic in the statement can split `>>` and grow tokens_.
  const Token token = peek();

  // `verify { ... }` is a verification scope. `verify runtime|hybrid { ... }`
  // opt into dynamic enforcement for unresolved clauses; `verify` stays a
  // contextual keyword for ordinary identifiers.
  if (check(TokenKind::Identifier) && token.text == "verify") {
    const Token& next = peek(1);
    if (next.kind == TokenKind::LBrace) return parse_verify();
    if (next.kind == TokenKind::Identifier &&
        (next.text == "runtime" || next.text == "hybrid"))
      return parse_verify();
  }
  // `reject { forbid P; ... }` and `reject runtime|hybrid { ... }` are
  // standalone rejection blocks. Conditional and operation-form rejection
  // remain unsupported with one explicit NRQ2022.
  if (check(TokenKind::Identifier) && token.text == "reject") {
    const Token& next = peek(1);
    if (next.kind == TokenKind::LBrace) return parse_reject();
    const bool mode_form =
        next.kind == TokenKind::Identifier &&
        (next.text == "runtime" || next.text == "hybrid");
    if (mode_form && peek(2).kind == TokenKind::LBrace) return parse_reject();
    const bool other_form = next.kind == TokenKind::Identifier && !mode_form;
    if (mode_form || other_form) {
      const Token keyword = advance();
      const Token form = advance();
      if (mode_form) {
        error_at(form, diag::kUnsupportedVerifyMode,
                 "'reject " + form.text +
                     "' requires a block: use 'reject " + form.text +
                     " { forbid P; ... }' for runtime rejection; conditional "
                     "or operation-form rejection is not available");
      } else {
        error_at(keyword, diag::kUnsupportedVerifyMode,
                 "standalone rejection accepts only 'reject { forbid P; ... }' "
                 "in NVE 1.185-beta; conditional or operation-form rejection is "
                 "not available, use 'verify { reject P; }' inside an ordinary "
                 "'if' statement");
      }
      if (check(TokenKind::LBrace)) {
        int depth = 0;
        do {
          if (check(TokenKind::LBrace)) {
            ++depth;
          } else if (check(TokenKind::RBrace)) {
            --depth;
          }
          advance();
        } while (depth > 0 && !check(TokenKind::EndOfFile));
      } else if (mode_form) {
        synchronize();
      } else {
        // Skip the unsupported rejection statement up to its ';' or the end of
        // the enclosing statement without consuming an enclosing '}'.
        int depth = 0;
        while (!check(TokenKind::EndOfFile)) {
          if (check(TokenKind::LBrace)) {
            ++depth;
          } else if (check(TokenKind::RBrace)) {
            if (depth == 0) break;
            --depth;
          } else if (check(TokenKind::Semicolon) && depth == 0) {
            advance();
            break;
          }
          advance();
        }
      }
      return nullptr;
    }
  }
  if (check(TokenKind::Identifier) && peek().text == "fallback")
    return parse_fallback();
  // `resolve` yields to the enclosing grouped attempt. A call to a function with
  // that name stays a call, so the statement form is only the bare keyword.
  if (check(TokenKind::Identifier) && peek().text == "resolve" &&
      peek(1).kind != TokenKind::LParen)
    return parse_resolve();
  // Contextual `seal`: a sealed declaration or an explicit transition. Plain
  // uses of an identifier named `seal` (`seal = 1;`, `seal();`, `seal.x`) stay
  // ordinary expressions.
  if (check(TokenKind::Identifier) && token.text == "seal") {
    const Token& next = peek(1);
    const bool transition_form =
        next.kind == TokenKind::Identifier && peek(2).kind == TokenKind::Semicolon;
    const bool inferred_form =
        next.kind == TokenKind::Identifier && peek(2).kind == TokenKind::Equal;
    if (transition_form || inferred_form ||
        starts_type_first_declaration_at(1))
      return parse_seal_statement();
  }

  if (check(TokenKind::LBrace)) return parse_block();
  // `register let x = ...` / `register var x = ...`: the binding lives in a
  // register, which Sema enforces by refusing to take its address or capture it.
  if (check(TokenKind::KwRegister)) {
    const Token keyword = advance();
    if (!check(TokenKind::KwLet) && !check(TokenKind::KwVar)) {
      error_at(peek(), diag::kExpectedToken,
               "expected 'let' or 'var' after 'register'");
      synchronize();
      return nullptr;
    }
    StmtPtr declaration = parse_variable_declaration();
    if (declaration != nullptr &&
        declaration->kind() == Stmt::Kind::VariableDeclaration) {
      static_cast<VariableDeclarationStmt&>(*declaration).set_register(true);
      static_cast<VariableDeclarationStmt&>(*declaration).set_register_location(
          keyword.location);
    }
    return declaration;
  }
  if ((check(TokenKind::KwLet) || check(TokenKind::KwVar)) &&
      (peek(1).kind == TokenKind::LParen || peek(1).kind == TokenKind::LBracket)) {
    // `var (int, int) pair = ...` declares a tuple-typed value, while
    // `var (a, b) = ...` is a destructuring pattern. The two share their first
    // token, and only a type can be followed by a name and an initializer.
    const std::size_t after_pattern = skip_type_tokens(1);
    const bool tuple_typed_declaration =
        peek(1).kind == TokenKind::LParen &&
        peek(after_pattern).kind == TokenKind::Identifier &&
        peek(after_pattern + 1).kind == TokenKind::Equal;
    if (!tuple_typed_declaration) return parse_destructuring();
  }
  if (check(TokenKind::KwLet) || check(TokenKind::KwVar)) {
    // `let Point { x, y } = p;` / `let mod.Point { x } = p;`: a struct pattern
    // starts a destructuring declaration rather than an ordinary variable.
    std::size_t look = 1;
    if (peek(look).kind == TokenKind::Identifier) {
      ++look;
      while (peek(look).kind == TokenKind::Dot &&
             peek(look + 1).kind == TokenKind::Identifier) {
        look += 2;
      }
      if (peek(look).kind == TokenKind::Less) {
        int depth = 0;
        while (peek(look).kind != TokenKind::EndOfFile) {
          if (peek(look).kind == TokenKind::Less) ++depth;
          else if (peek(look).kind == TokenKind::Greater) --depth;
          else if (peek(look).kind == TokenKind::GreaterGreater) depth -= 2;
          ++look;
          if (depth <= 0) break;
        }
      }
      if (peek(look).kind == TokenKind::LBrace) return parse_destructuring();
    }
  }
  if (check(TokenKind::At)) {
    advance();  // '@'
    if (!(check(TokenKind::Identifier) && peek().text == "Nullable")) {
      error_at(peek(), diag::kExpectedToken, "expected 'Nullable' after '@'");
      synchronize();
      return nullptr;
    }
    advance();
    if (check(TokenKind::KwLet) || check(TokenKind::KwVar) || check(TokenKind::KwConst))
      return parse_variable_declaration(true);
    if (starts_type_first_declaration())
      return parse_type_first_declaration(true, BindingKind::Var);
    error_at(peek(), diag::kExpectedToken,
             "expected a variable declaration after '@Nullable'");
    synchronize();
    return nullptr;
  }
  if (check(TokenKind::KwLet) || check(TokenKind::KwVar) || check(TokenKind::KwConst)) {
    return parse_variable_declaration();
  }
  if (starts_type_first_declaration()) {
    return parse_type_first_declaration(false, BindingKind::Var);
  }
  // `name:` at the start of a statement names the statement after it. A
  // declaration cannot start this way (`var name: T` was removed), so the shape
  // is unambiguous.
  if (check(TokenKind::Identifier) && peek(1).kind == TokenKind::Colon) {
    return parse_label();
  }
  if (check(TokenKind::Identifier) && peek().text == "task_scope" &&
      peek(1).kind == TokenKind::LBrace) {
    const Token kw = advance();
    auto body = parse_block();
    return make_unique<TaskScopeStmt>(kw.location, move(body));
  }
  if (check(TokenKind::KwAwait) && peek(1).kind == TokenKind::KwFor) {
    return parse_stream_for();
  }
  if (check(TokenKind::Identifier) && peek().text == "with_timeout" &&
      peek(1).kind == TokenKind::LParen) {
    return parse_with_timeout();
  }
  if (check(TokenKind::KwDo)) {
    return parse_do_while();
  }
  if (check(TokenKind::KwGoto)) {
    return parse_goto();
  }
  if (check(TokenKind::KwIf)) {
    return parse_if();
  }
  if (check(TokenKind::KwWhile)) {
    return parse_while();
  }
  if (check(TokenKind::KwFor)) {
    return parse_for();
  }
  if (check(TokenKind::KwBreak)) {
    return parse_break();
  }
  if (check(TokenKind::KwContinue)) {
    return parse_continue();
  }
  if (check(TokenKind::KwSwitch)) {
    return parse_switch();
  }
  if (check(TokenKind::KwMatch)) {
    return parse_match_statement();
  }
  if (check(TokenKind::KwCase) || check(TokenKind::KwDefault)) {
    error_at(token, diag::kUnexpectedToken,
             "'" + string(token_kind_name(token.kind)) +
                 "' is only valid inside a 'switch' body");
    advance();
    synchronize();
    return nullptr;
  }
  if (check(TokenKind::KwDefer)) {
    const Token keyword = advance();
    ExprPtr expression = parse_expression();
    expect(TokenKind::Semicolon, "after the deferred cleanup call");
    return make_unique<DeferredCleanupStmt>(keyword.location,
                                            move(expression));
  }
  if (check(TokenKind::KwReturn)) {
    const Token keyword = advance();
    ExprPtr value;
    if (!check(TokenKind::Semicolon)) value = parse_expression();
    expect(TokenKind::Semicolon, "after the return statement");
    return make_unique<ReturnStmt>(keyword.location, move(value));
  }
  if (is_reserved_future_keyword(token.kind)) {
    report_phase_gap(token, token_kind_name(token.kind), phase_for_keyword(token.kind));
    advance();
    synchronize();
    return nullptr;
  }
  if (check(TokenKind::Semicolon)) {
    advance();
    return nullptr;
  }
  return parse_assignment_or_expression();
}

namespace {
bool pattern_can_end_before(TokenKind kind) {
  switch (kind) {
    case TokenKind::Comma:
    case TokenKind::RParen:
    case TokenKind::RBracket:
    case TokenKind::RBrace:
    case TokenKind::FatArrow:
    case TokenKind::KwIf:
    case TokenKind::Colon:
    case TokenKind::Equal:
    case TokenKind::Pipe:
    case TokenKind::DotDot:
    case TokenKind::DotDotEqual:
    case TokenKind::EndOfFile:
      return true;
    default:
      return false;
  }
}
}  // namespace

PatternPtr Parser::parse_pattern_literal() {
  const Token token = advance();
  ExprPtr expression;
  auto pattern = make_unique<Pattern>(PatternKind::Literal, token.location);
  switch (token.kind) {
    case TokenKind::IntegerLiteral:
      expression = make_unique<IntegerLiteralExpr>(
          token.location, token.integer_value, token.suffix, /*null_pointer=*/false,
          token.exceeds_signed_range);
      pattern->literal_kind = PatternLiteralKind::Integer;
      pattern->int_value = token.integer_value;
      break;
    case TokenKind::FloatLiteral:
      expression =
          make_unique<FloatLiteralExpr>(token.location, token.float_value, token.suffix);
      pattern->literal_kind = PatternLiteralKind::Float;
      pattern->float_value = token.float_value;
      break;
    case TokenKind::CharLiteral:
      expression = make_unique<CharLiteralExpr>(token.location, token.char_value);
      pattern->literal_kind = PatternLiteralKind::Char;
      pattern->int_value = static_cast<long long>(token.char_value);
      break;
    case TokenKind::StringLiteral:
      expression = make_unique<StringLiteralExpr>(token.location, token.string_value);
      pattern->literal_kind = PatternLiteralKind::String;
      pattern->string_value = token.string_value;
      break;
    case TokenKind::KwTrue:
      expression = make_unique<BoolLiteralExpr>(token.location, true);
      pattern->literal_kind = PatternLiteralKind::Bool;
      pattern->bool_value = true;
      break;
    case TokenKind::KwFalse:
      expression = make_unique<BoolLiteralExpr>(token.location, false);
      pattern->literal_kind = PatternLiteralKind::Bool;
      pattern->bool_value = false;
      break;
    default:
      error_at(token, diag::kExpectedToken, "expected a literal pattern");
      expression = make_unique<IntegerLiteralExpr>(token.location, 0);
      break;
  }
  pattern->literal_expr = move(expression);
  return pattern;
}

PatternPtr Parser::parse_pattern_range_endpoint() {
  if (check(TokenKind::Minus) || check(TokenKind::Plus)) {
    const Token sign = advance();
    if (check(TokenKind::IntegerLiteral) || check(TokenKind::FloatLiteral)) {
      PatternPtr endpoint = parse_pattern_literal();
      endpoint->literal_expr = make_unique<UnaryExpr>(
          sign.location,
          sign.kind == TokenKind::Minus ? UnaryOp::Negate : UnaryOp::Plus,
          move(endpoint->literal_expr));
      if (endpoint->literal_kind == PatternLiteralKind::Integer)
        endpoint->int_value = sign.kind == TokenKind::Minus ? -endpoint->int_value
                                                            : endpoint->int_value;
      if (endpoint->literal_kind == PatternLiteralKind::Float)
        endpoint->float_value = sign.kind == TokenKind::Minus
                                    ? -endpoint->float_value
                                    : endpoint->float_value;
      endpoint->location = sign.location;
      return endpoint;
    }
    error_at(peek(), diag::kExpectedToken,
             "expected a literal after the range bound sign");
    return make_unique<Pattern>(PatternKind::Literal, sign.location);
  }
  if (check(TokenKind::IntegerLiteral) || check(TokenKind::FloatLiteral) ||
      check(TokenKind::CharLiteral)) {
    return parse_pattern_literal();
  }
  if (check(TokenKind::Identifier) && peek().text != "_") {
    const Token name = advance();
    auto binding = make_unique<Pattern>(PatternKind::Binding, name.location);
    binding->binding.name = name.text;
    binding->binding.location = name.location;
    return binding;
  }
  error_at(peek(), diag::kExpectedToken, "expected a range bound");
  return make_unique<Pattern>(PatternKind::Literal, peek().location);
}

PatternPtr Parser::parse_pattern_atom() {
  if (at_parse_depth_limit()) {
    report_parse_depth_limit();
    auto wildcard = make_unique<Pattern>(PatternKind::Wildcard, peek().location);
    if (!check(TokenKind::EndOfFile)) advance();
    return wildcard;
  }
  DepthGuard depth_guard(*this);

  auto finish_with_range = [&](PatternPtr pattern) -> PatternPtr {
    if (!check(TokenKind::DotDot) && !check(TokenKind::DotDotEqual)) return pattern;
    const bool inclusive = check(TokenKind::DotDotEqual);
    advance();
    PatternPtr upper = parse_pattern_range_endpoint();
    auto range = make_unique<Pattern>(PatternKind::Range, pattern->location);
    range->range_inclusive = inclusive;
    range->range_lower = move(pattern);
    range->range_upper = move(upper);
    return range;
  };

  if (check(TokenKind::DotDot)) {
    const Token dots = advance();
    return make_unique<Pattern>(PatternKind::Rest, dots.location);
  }

  if (check(TokenKind::LParen)) {
    const Token open = advance();
    if (match(TokenKind::RParen)) {
      return make_unique<Pattern>(PatternKind::Tuple, open.location);
    }
    vector<PatternPtr> elements;
    bool saw_comma = false;
    while (!check(TokenKind::RParen) && !check(TokenKind::EndOfFile)) {
      elements.push_back(parse_pattern());
      if (!match(TokenKind::Comma)) break;
      saw_comma = true;
    }
    expect(TokenKind::RParen, "to close tuple pattern");
    if (elements.size() == 1 && !saw_comma) return finish_with_range(move(elements[0]));
    auto tuple = make_unique<Pattern>(PatternKind::Tuple, open.location);
    tuple->elements = move(elements);
    return finish_with_range(move(tuple));
  }

  if (check(TokenKind::LBracket)) {
    const Token open = advance();
    auto array = make_unique<Pattern>(PatternKind::Array, open.location);
    while (!check(TokenKind::RBracket) && !check(TokenKind::EndOfFile)) {
      if (check(TokenKind::DotDot)) {
        const Token dots = advance();
        array->has_rest = true;
        array->rest_index = array->elements.size();
        array->elements.push_back(make_unique<Pattern>(PatternKind::Rest, dots.location));
      } else {
        array->elements.push_back(parse_pattern());
      }
      if (!match(TokenKind::Comma)) break;
    }
    expect(TokenKind::RBracket, "to close array pattern");
    return finish_with_range(move(array));
  }

  if (check(TokenKind::IntegerLiteral) || check(TokenKind::FloatLiteral) ||
      check(TokenKind::CharLiteral) || check(TokenKind::StringLiteral) ||
      check(TokenKind::KwTrue) || check(TokenKind::KwFalse)) {
    return finish_with_range(parse_pattern_literal());
  }

  if (check(TokenKind::Minus) || check(TokenKind::Plus)) {
    const Token sign = advance();
    if (!check(TokenKind::IntegerLiteral) && !check(TokenKind::FloatLiteral)) {
      error_at(peek(), diag::kExpectedToken,
               "expected a numeric literal after '" + sign.text + "' in a pattern");
      return make_unique<Pattern>(PatternKind::Wildcard, sign.location);
    }
    PatternPtr literal = parse_pattern_literal();
    literal->literal_expr = make_unique<UnaryExpr>(
        sign.location,
        sign.kind == TokenKind::Minus ? UnaryOp::Negate : UnaryOp::Plus,
        move(literal->literal_expr));
    if (literal->literal_kind == PatternLiteralKind::Integer)
      literal->int_value = sign.kind == TokenKind::Minus ? -literal->int_value
                                                         : literal->int_value;
    if (literal->literal_kind == PatternLiteralKind::Float)
      literal->float_value = sign.kind == TokenKind::Minus ? -literal->float_value
                                                           : literal->float_value;
    literal->location = sign.location;
    return finish_with_range(move(literal));
  }

  // `Type name` starting with a type keyword, like `int inner` or
  // `string_owned base`. A type keyword can never begin a variant, struct, or
  // constant label, so it is always an explicit binding annotation.
  if (is_type_keyword(peek().kind) ||
      (check(TokenKind::KwFn) && peek(1).kind == TokenKind::LParen)) {
    const std::size_t after_type = skip_type_tokens(0);
    if (after_type > 0 && peek(after_type).kind == TokenKind::Identifier &&
        pattern_can_end_before(peek(after_type + 1).kind)) {
      Type declared = parse_type_annotation();
      const Token name = advance();
      auto binding = make_unique<Pattern>(PatternKind::Binding, name.location);
      binding->binding.type = declared;
      binding->binding.has_explicit_type = true;
      binding->binding.name = name.text;
      binding->binding.location = name.location;
      return finish_with_range(move(binding));
    }
  }

  if (check(TokenKind::Identifier)) {
    // `_` is the wildcard unless it is explicitly being bound with `@`.
    if (peek().text == "_" && peek(1).kind != TokenKind::At) {
      const Token underscore = advance();
      return finish_with_range(
          make_unique<Pattern>(PatternKind::Wildcard, underscore.location));
    }

    // `name @ subpattern`.
    if (peek(1).kind == TokenKind::At) {
      const Token name = advance();
      advance();  // '@'
      auto binding = make_unique<Pattern>(PatternKind::Binding, name.location);
      binding->binding.name = name.text;
      binding->binding.location = name.location;
      if (check(TokenKind::DotDot) || check(TokenKind::DotDotEqual)) {
        error_at(peek(), diag::kExpectedToken,
                 "expected a pattern after '@', not a range");
        return binding;
      }
      binding->subpattern = parse_pattern_atom();
      return finish_with_range(move(binding));
    }

    // `Type name`: an explicit payload/destructuring binding annotation. Only
    // accept it when the token after the type and name can end a pattern, so
    // `Option<int>.Some(x)` and `Option<int> { ... }` are not misread.
    const std::size_t after_type = skip_type_tokens(0);
    if (after_type > 0 && peek(after_type).kind == TokenKind::Identifier &&
        pattern_can_end_before(peek(after_type + 1).kind)) {
      Type declared = parse_type_annotation();
      const Token name = advance();
      auto binding = make_unique<Pattern>(PatternKind::Binding, name.location);
      binding->binding.type = declared;
      binding->binding.has_explicit_type = true;
      binding->binding.name = name.text;
      binding->binding.location = name.location;
      return finish_with_range(move(binding));
    }

    // A path that names a variant, a struct, or a constant label.
    const Token first = advance();
    vector<string> segments{first.text};
    vector<Type> type_arguments;
    bool has_type_arguments = false;
    while (true) {
      if (check(TokenKind::Less)) {
        type_arguments = parse_generic_type_arguments();
        has_type_arguments = true;
        continue;
      }
      if (check(TokenKind::Dot) && peek(1).kind == TokenKind::Identifier) {
        advance();  // '.'
        segments.push_back(advance().text);
        continue;
      }
      break;
    }

    if (check(TokenKind::LParen)) {
      advance();  // '('
      auto variant = make_unique<Pattern>(PatternKind::Variant, first.location);
      variant->pattern_variant_name = segments.back();
      for (std::size_t i = 0; i + 1 < segments.size(); ++i) {
        if (!variant->pattern_enum_name.empty()) variant->pattern_enum_name += ".";
        variant->pattern_enum_name += segments[i];
      }
      if (has_type_arguments) variant->pattern_type_args = move(type_arguments);
      variant->has_parens = true;
      if (!check(TokenKind::RParen)) {
        while (true) {
          if (check(TokenKind::RParen)) break;
          variant->elements.push_back(parse_pattern());
          if (!match(TokenKind::Comma)) break;
        }
      }
      expect(TokenKind::RParen, "to close variant pattern payload");
      return finish_with_range(move(variant));
    }

    if (check(TokenKind::LBrace)) {
      advance();  // '{'
      auto structure = make_unique<Pattern>(PatternKind::Struct, first.location);
      for (const string& segment : segments) {
        if (!structure->struct_name.empty()) structure->struct_name += ".";
        structure->struct_name += segment;
      }
      if (has_type_arguments) structure->pattern_type_args = move(type_arguments);
      while (!check(TokenKind::RBrace) && !check(TokenKind::EndOfFile)) {
        if (check(TokenKind::DotDot)) {
          advance();
          structure->has_rest = true;
          structure->rest_index = structure->fields.size();
          match(TokenKind::Comma);
          continue;
        }
        const Token field_name =
            expect(TokenKind::Identifier, "struct field name in pattern");
        PatternField field;
        field.name = field_name.text;
        field.location = field_name.location;
        if (match(TokenKind::Colon)) {
          field.pattern = parse_pattern();
        } else {
          auto shorthand = make_unique<Pattern>(PatternKind::Binding, field_name.location);
          shorthand->binding.name = field_name.text;
          shorthand->binding.location = field_name.location;
          shorthand->binding.shorthand = true;
          field.pattern = move(shorthand);
        }
        structure->fields.push_back(move(field));
        if (!match(TokenKind::Comma)) break;
      }
      expect(TokenKind::RBrace, "to close struct pattern");
      return finish_with_range(move(structure));
    }

    if (segments.size() == 1 && !has_type_arguments) {
      auto binding = make_unique<Pattern>(PatternKind::Binding, first.location);
      binding->binding.name = first.text;
      binding->binding.location = first.location;
      return finish_with_range(move(binding));
    }
    if (has_type_arguments && segments.size() == 1) {
      error_at(peek(), diag::kExpectedToken,
               "expected '(' or '{' after generic pattern type '" + first.text + "'");
      return make_unique<Pattern>(PatternKind::Wildcard, first.location);
    }

    // A dotted path without a payload is a constant/enumerator/unit-variant
    // label. Build the same expression shape the expression parser produces so
    // Sema can resolve and fold it through its ordinary constant path.
    ExprPtr expression;
    if (has_type_arguments) {
      string generic_base;
      for (std::size_t i = 0; i + 1 < segments.size(); ++i) {
        if (!generic_base.empty()) generic_base += ".";
        generic_base += segments[i];
      }
      expression = make_unique<MemberAccessExpr>(
          first.location,
          make_unique<NameExpr>(first.location, generic_base), segments.back());
      static_cast<MemberAccessExpr&>(*expression).set_type_arguments(move(type_arguments));
    } else {
      expression = make_unique<NameExpr>(first.location, segments[0]);
      for (std::size_t i = 1; i < segments.size(); ++i) {
        expression = make_unique<MemberAccessExpr>(
            first.location, move(expression), segments[i]);
      }
    }
    auto literal = make_unique<Pattern>(PatternKind::Literal, first.location);
    literal->literal_expr = move(expression);
    return finish_with_range(move(literal));
  }

  error_at(peek(), diag::kExpectedToken,
           "expected a pattern, found " + describe_token(peek()));
  auto placeholder = make_unique<Pattern>(PatternKind::Wildcard, peek().location);
  if (!check(TokenKind::EndOfFile)) advance();
  return placeholder;
}

PatternPtr Parser::parse_pattern_or() {
  PatternPtr first = parse_pattern_atom();
  if (!check(TokenKind::Pipe)) return first;
  auto alternation = make_unique<Pattern>(PatternKind::Or, first->location);
  alternation->elements.push_back(move(first));
  while (match(TokenKind::Pipe)) {
    alternation->elements.push_back(parse_pattern_atom());
  }
  return alternation;
}

PatternPtr Parser::parse_pattern() {
  if (at_parse_depth_limit()) {
    report_parse_depth_limit();
    return make_unique<Pattern>(PatternKind::Wildcard, peek().location);
  }
  DepthGuard depth_guard(*this);
  return parse_pattern_or();
}

StmtPtr Parser::parse_destructuring() {
  const Token kw = advance();
  const BindingKind binding = kw.kind == TokenKind::KwLet ? BindingKind::Let : BindingKind::Var;
  PatternPtr pattern = parse_pattern();
  expect(TokenKind::Equal, "before destructuring initializer");
  ExprPtr value = parse_expression();
  expect(TokenKind::Semicolon, "after destructuring statement");
  return make_unique<DestructuringStmt>(kw.location, binding, move(pattern), move(value));
}

bool Parser::starts_type_first_declaration() const {
  return starts_type_first_declaration_at(0);
}

bool Parser::starts_type_first_declaration_at(std::size_t offset) const {
  if (is_type_keyword(peek(offset).kind)) return true;
  if (peek(offset).kind == TokenKind::KwFn && peek(offset + 1).kind == TokenKind::LParen) {
    const std::size_t after_type = skip_type_tokens(offset);
    if (after_type > offset && peek(after_type).kind == TokenKind::Identifier) {
      const TokenKind after_name = peek(after_type + 1).kind;
      return after_name == TokenKind::Equal || after_name == TokenKind::Semicolon;
    }
    return false;
  }
  if (!((peek(offset).kind == TokenKind::Identifier) ||
        peek(offset).kind == TokenKind::LParen))
    return false;
  if (peek(offset).text == "ptr" &&
      (is_type_keyword(peek(offset + 1).kind) ||
       peek(offset + 1).kind == TokenKind::Identifier ||
       peek(offset + 1).kind == TokenKind::KwFn ||
       peek(offset + 1).kind == TokenKind::KwFunction))
    return true;
  if (peek(offset).text == "managed" && peek(offset + 1).kind == TokenKind::Less)
    return true;
  if ((peek(offset).text == "owned_array" || peek(offset).text == "array_view" ||
       peek(offset).text == "soa" || peek(offset).text == "Result" ||
       peek(offset).text == "Task") &&
      peek(offset + 1).kind == TokenKind::Less)
    return true;
  // Every other shape - a tuple, an array of a named type, `dynamic_array<T>`, a
  // qualified name - begins with a token an expression statement can also begin
  // with, so the declaration is confirmed by scanning the whole type and asking
  // whether a name and an initializer follow it. `values[0] = 5;` scans as a type
  // followed by `=`, which fails the name test and stays an expression.
  const std::size_t after_type = skip_type_tokens(offset);
  if (after_type > offset &&
      peek(after_type).kind == TokenKind::Identifier) {
    const TokenKind after_name = peek(after_type + 1).kind;
    return after_name == TokenKind::Equal || after_name == TokenKind::Semicolon;
  }
  return false;
}

std::size_t Parser::skip_type_tokens(std::size_t offset) const {
  if (peek(offset).kind == TokenKind::EndOfFile) return offset;

  if (peek(offset).text == "readonly" &&
      (is_type_keyword(peek(offset + 1).kind) ||
       peek(offset + 1).kind == TokenKind::Identifier ||
       peek(offset + 1).kind == TokenKind::LParen ||
       peek(offset + 1).kind == TokenKind::KwFn)) {
    offset = skip_type_tokens(offset + 1);
    if (peek(offset).kind == TokenKind::Amp) ++offset;
    return offset;
  } else if (peek(offset).text == "ptr" && peek(offset + 1).kind == TokenKind::KwFunction) {
    offset += 2;
  } else if (peek(offset).text == "shared" && peek(offset + 1).text == "ptr") {
    return skip_type_tokens(offset + 2);
  } else if (peek(offset).text == "owned" && peek(offset + 1).text == "ptr") {
    return skip_type_tokens(offset + 2);
  } else if (peek(offset).text == "owned" &&
             (peek(offset + 1).text == "file" || peek(offset + 1).text == "socket" ||
              peek(offset + 1).text == "mutex" || peek(offset + 1).text == "mapping" ||
              peek(offset + 1).text == "secure") &&
             peek(offset + 2).text == "ptr") {
    return skip_type_tokens(offset + 3);
  } else if (peek(offset).text == "ptr" &&
      (is_type_keyword(peek(offset + 1).kind) ||
       peek(offset + 1).kind == TokenKind::Identifier ||
       peek(offset + 1).kind == TokenKind::LParen ||
       peek(offset + 1).kind == TokenKind::KwFn)) {
    return skip_type_tokens(offset + 1);
  } else if (peek(offset).kind == TokenKind::KwFn &&
             peek(offset + 1).kind == TokenKind::LParen) {
    ++offset;  // 'fn'
    int depth = 0;
    while (true) {
      const TokenKind kind = peek(offset).kind;
      if (kind == TokenKind::EndOfFile) return offset;
      if (kind == TokenKind::LParen) ++depth;
      else if (kind == TokenKind::RParen) --depth;
      ++offset;
      if (depth == 0) break;
    }
    if (peek(offset).kind == TokenKind::Arrow) {
      offset = skip_type_tokens(offset + 1);
    }
  } else if (peek(offset).kind == TokenKind::LParen) {
    // A tuple type: skip to the parenthesis that closes the one we are on.
    int depth = 0;
    while (true) {
      const TokenKind kind = peek(offset).kind;
      if (kind == TokenKind::EndOfFile) return offset;
      if (kind == TokenKind::LParen) ++depth;
      else if (kind == TokenKind::RParen) --depth;
      ++offset;
      if (depth == 0) break;
    }
  } else if (is_type_keyword(peek(offset).kind) ||
             peek(offset).kind == TokenKind::Identifier) {
    ++offset;
    // Generic arguments and qualified names may follow in either order.
    while (true) {
      if (peek(offset).kind == TokenKind::Less) {
        int depth = 0;
        while (true) {
          const TokenKind kind = peek(offset).kind;
          if (kind == TokenKind::EndOfFile) return offset;
          if (kind == TokenKind::Less) {
            ++depth;
          } else if (kind == TokenKind::Greater) {
            --depth;
          } else if (kind == TokenKind::GreaterGreater) {
            depth -= 2;
            if (depth <= 0) {
              ++offset;
              break;
            }
          }
          ++offset;
          if (depth == 0) break;
        }
      } else if (peek(offset).kind == TokenKind::Dot &&
                 peek(offset + 1).kind == TokenKind::Identifier) {
        offset += 2;
      } else if (peek(offset).kind == TokenKind::ColonColon &&
                 peek(offset + 1).kind == TokenKind::Identifier) {
        // `T::Item`: an associated-type projection in a declaration's type.
        offset += 2;
      } else {
        break;
      }
    }
  } else {
    return offset;
  }

  // Array suffixes: `[N]`, `[]`, and several of them.
  while (peek(offset).kind == TokenKind::LBracket) {
    int depth = 0;
    while (true) {
      const TokenKind kind = peek(offset).kind;
      if (kind == TokenKind::EndOfFile) return offset;
      if (kind == TokenKind::LBracket) ++depth;
      else if (kind == TokenKind::RBracket) --depth;
      ++offset;
      if (depth == 0) break;
    }
  }
  // The legacy pointer suffix `T*` (and `T**`) belongs to the type. It is only
  // read when a declared name and an initializer follow, so `x * y;` stays a
  // multiplication expression statement.
  std::size_t stars = 0;
  while (peek(offset + stars).kind == TokenKind::Star) ++stars;
  if (stars > 0 && peek(offset + stars).kind == TokenKind::Identifier &&
      peek(offset + stars + 1).kind == TokenKind::Equal) {
    offset += stars;
  }
  return offset;
}

StmtPtr Parser::parse_type_first_declaration(bool nullable, BindingKind binding) {
  const Token start = peek();
  const Type annotation = parse_type_annotation();
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kExpectedToken,
             "expected a variable name after the type, found " + describe_token(peek()));
    synchronize();
    return nullptr;
  }
  const Token name = advance();
  if (!check(TokenKind::Equal)) {
    error_at(peek(), kUnknownType,
             "'" + name.text + "' must be initialized: variables require an initializer");
    synchronize();
    return nullptr;
  }
  advance();  // '='
  // A bare brace initializer takes its type from the declaration, so it is parsed
  // as the struct literal the annotation names: `Point p = {1, 2};`.
  ExprPtr initializer;
    if (check(TokenKind::Identifier) && peek().text == "uninit") {
    const Token uninit_token = advance();
    if (!annotation.is_struct())
      error_at(uninit_token, diag::kTypeMismatch,
               "'uninit' requires a struct type, not '" + annotation.to_string() + "'");
    auto init_expr = make_unique<StructInitExpr>(
        uninit_token.location,
        annotation.has_type_arguments() ? annotation.generic_base_name()
                                        : annotation.to_string());
    if (annotation.has_type_arguments())
      init_expr->set_type_arguments(annotation.type_arguments());
    initializer = move(init_expr);
  } else if (check(TokenKind::LBrace)) {
    if (!annotation.is_struct()) {
      error_at(peek(), diag::kTypeMismatch,
               "a brace initializer requires a struct type, not '" +
                   annotation.to_string() + "'");
      // Consume the balanced braces so the following statement still parses.
      int brace_depth = 0;
      do {
        if (check(TokenKind::EndOfFile)) break;
        if (check(TokenKind::LBrace)) ++brace_depth;
        else if (check(TokenKind::RBrace)) --brace_depth;
        advance();
      } while (brace_depth > 0);
      expect(TokenKind::Semicolon, "after the variable initializer");
      return nullptr;
    }
    initializer = parse_struct_init(
        annotation.has_type_arguments() ? annotation.generic_base_name()
                                        : annotation.to_string(),
        peek().location);
    if (annotation.has_type_arguments()) {
      static_cast<StructInitExpr&>(*initializer)
          .set_type_arguments(annotation.type_arguments());
    }
  } else {
    initializer = parse_expression();
  }
  expect(TokenKind::Semicolon, "after the variable initializer");
  return make_unique<VariableDeclarationStmt>(start.location, binding, name.text, true,
                                              annotation, move(initializer), nullable);
}

StmtPtr Parser::parse_seal_statement() {
  const Token keyword = advance();  // contextual 'seal'
  // `seal name;`: transition an existing, fully initialized local binding.
  if (check(TokenKind::Identifier) && peek(1).kind == TokenKind::Semicolon) {
    const Token name = advance();
    advance();  // ';'
    return make_unique<SealStmt>(keyword.location, name.text);
  }
  // `seal name = value;`: sealed declaration with an inferred type.
  if (check(TokenKind::Identifier) && peek(1).kind == TokenKind::Equal) {
    const Token name = advance();
    advance();  // '='
    ExprPtr initializer = parse_expression();
    expect(TokenKind::Semicolon, "after the sealed initializer");
    auto declaration = make_unique<VariableDeclarationStmt>(
        keyword.location, BindingKind::Let, name.text, false, Type{},
        move(initializer), false);
    declaration->set_sealed(true);
    return declaration;
  }
  // `seal T name = value;`: type-first sealed declaration.
  if (starts_type_first_declaration()) {
    StmtPtr declaration = parse_type_first_declaration(false, BindingKind::Let);
    if (declaration != nullptr &&
        declaration->kind() == Stmt::Kind::VariableDeclaration)
      static_cast<VariableDeclarationStmt&>(*declaration).set_sealed(true);
    return declaration;
  }
  error_at(peek(), diag::kExpectedToken,
           "expected 'seal name;', 'seal name = value;', or "
           "'seal Type name = value;'");
  synchronize();
  return nullptr;
}

StmtPtr Parser::parse_variable_declaration(bool nullable) {
  const Token keyword = advance();
  const BindingKind binding = keyword.kind == TokenKind::KwLet     ? BindingKind::Let
                              : keyword.kind == TokenKind::KwVar   ? BindingKind::Var
                                                                   : BindingKind::Const;
  // The explicit type is written before the name, so a declaration that starts
  // with a type is the only form that carries one.
  if (starts_type_first_declaration())
    return parse_type_first_declaration(nullable, binding);
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kExpectedToken,
             "expected a variable name or a type after '" + keyword.text + "', found " +
                 describe_token(peek()));
    synchronize();
    return nullptr;
  }
  const Token name = advance();

  // `var x: int = 5;` is the old name-first spelling. It is reported at the colon
  // rather than parsed, because the type belongs in front of the name.
  if (check(TokenKind::Colon)) {
    const Token colon = advance();
    error_at(colon, diag::kExpectedToken,
             "explicit types are written before the name: '" + keyword.text +
                 " <type> " + name.text + " = ...'");
    synchronize();
    return nullptr;
  }

  if (!check(TokenKind::Equal)) {
    error_at(peek(), kUnknownType,
             "'" + name.text + "' must be initialized: variables require an initializer");
    synchronize();
    return nullptr;
  }
  advance();  // '='
  ExprPtr initializer = parse_expression();
  expect(TokenKind::Semicolon, "after the variable initializer");
  return make_unique<VariableDeclarationStmt>(keyword.location, binding, name.text,
                                              false, Type::error(),
                                              move(initializer), nullable);
}

StmtPtr Parser::parse_assignment_or_expression() {
  const Token start = peek();
  ExprPtr expr = parse_expression();
  if (!expr) return nullptr;

  if (match(TokenKind::Equal)) {
    ExprPtr value = parse_expression();
    expect(TokenKind::Semicolon, "after the assignment");
    return make_unique<AssignmentStmt>(start.location, move(expr), move(value));
  }

  BinaryOp comp_op;
  bool is_compound = false;
  switch (peek().kind) {
    case TokenKind::PlusEqual: comp_op = BinaryOp::Add; is_compound = true; break;
    case TokenKind::MinusEqual: comp_op = BinaryOp::Subtract; is_compound = true; break;
    case TokenKind::StarEqual: comp_op = BinaryOp::Multiply; is_compound = true; break;
    case TokenKind::SlashEqual: comp_op = BinaryOp::Divide; is_compound = true; break;
    case TokenKind::PercentEqual: comp_op = BinaryOp::Remainder; is_compound = true; break;
    case TokenKind::AmpEqual: comp_op = BinaryOp::BitwiseAnd; is_compound = true; break;
    case TokenKind::PipeEqual: comp_op = BinaryOp::BitwiseOr; is_compound = true; break;
    case TokenKind::CaretEqual: comp_op = BinaryOp::BitwiseXor; is_compound = true; break;
    case TokenKind::LessLessEqual: comp_op = BinaryOp::ShiftLeft; is_compound = true; break;
    case TokenKind::GreaterGreaterEqual: comp_op = BinaryOp::ShiftRight; is_compound = true; break;
    default: break;
  }
  if (is_compound) {
    advance();  // compound op
    ExprPtr value = parse_expression();
    expect(TokenKind::Semicolon, "after the compound assignment");
    return make_unique<CompoundAssignmentStmt>(start.location, comp_op, move(expr), move(value));
  }

  expect(TokenKind::Semicolon, "after the expression");
  return make_unique<ExprStmt>(start.location, move(expr));
}

StmtPtr Parser::parse_if() {
  const Token if_tok = advance();
  expect(TokenKind::LParen, "after 'if'");
  ExprPtr condition = parse_expression();
  expect(TokenKind::RParen, "after the 'if' condition");
  if (!check(TokenKind::LBrace)) {
    error_at(peek(), diag::kExpectedToken, "expected '{' to start the 'if' body");
    synchronize();
    return nullptr;
  }
  auto then_branch = parse_block();
  StmtPtr else_branch = nullptr;
  if (match(TokenKind::KwElse)) {
    if (check(TokenKind::KwIf)) {
      else_branch = parse_if();
    } else if (check(TokenKind::LBrace)) {
      else_branch = parse_block();
    } else {
      error_at(peek(), diag::kExpectedToken, "expected '{' or 'if' after 'else'");
      synchronize();
    }
  }
  return make_unique<IfStmt>(if_tok.location, move(condition),
                             move(then_branch), move(else_branch));
}

StmtPtr Parser::parse_while() {
  const Token while_tok = advance();
  expect(TokenKind::LParen, "after 'while'");
  ExprPtr condition = parse_expression();
  expect(TokenKind::RParen, "after the 'while' condition");
  if (!check(TokenKind::LBrace)) {
    error_at(peek(), diag::kExpectedToken, "expected '{' to start the 'while' body");
    synchronize();
    return nullptr;
  }
  auto body = parse_block();
  return make_unique<WhileStmt>(while_tok.location, move(condition), move(body));
}

StmtPtr Parser::parse_for() {
  const Token for_tok = advance();

  // `for item in container { body }` (and optional parenthesized `for (item in container) { body }`).
  if (check(TokenKind::Identifier) &&
      peek(1).kind == TokenKind::Identifier && peek(1).text == "in") {
    const Token item_tok = advance();
    advance();  // 'in'
    const bool prev_allow_struct_init = allow_struct_init_;
    allow_struct_init_ = false;
    ExprPtr container = parse_expression();
    allow_struct_init_ = prev_allow_struct_init;
    if (!check(TokenKind::LBrace)) {
      error_at(peek(), diag::kExpectedToken, "expected '{' to start the 'for' body");
      synchronize();
      return nullptr;
    }
    auto body = parse_block();
    return make_unique<ForInStmt>(for_tok.location, item_tok.text, item_tok.location,
                                  move(container), move(body));
  }
  if (check(TokenKind::LParen) &&
      peek(1).kind == TokenKind::Identifier &&
      peek(2).kind == TokenKind::Identifier && peek(2).text == "in") {
    advance();  // '('
    const Token item_tok = advance();
    advance();  // 'in'
    ExprPtr container = parse_expression();
    expect(TokenKind::RParen, "after the 'for' loop container");
    if (!check(TokenKind::LBrace)) {
      error_at(peek(), diag::kExpectedToken, "expected '{' to start the 'for' body");
      synchronize();
      return nullptr;
    }
    auto body = parse_block();
    return make_unique<ForInStmt>(for_tok.location, item_tok.text, item_tok.location,
                                  move(container), move(body));
  }

  expect(TokenKind::LParen, "after 'for'");

  StmtPtr initializer = nullptr;
  if (check(TokenKind::KwLet) || check(TokenKind::KwVar) || check(TokenKind::KwConst)) {
    initializer = parse_variable_declaration();
  } else if (starts_type_first_declaration()) {
    initializer = parse_type_first_declaration(false, BindingKind::Var);
  } else if (match(TokenKind::Semicolon)) {
    initializer = nullptr;
  } else {
    initializer = parse_assignment_or_expression();
  }

  ExprPtr condition = nullptr;
  if (!check(TokenKind::Semicolon)) {
    condition = parse_expression();
  }
  expect(TokenKind::Semicolon, "after the 'for' condition");

  StmtPtr step = nullptr;
  if (!check(TokenKind::RParen)) {
    const Token start = peek();
    ExprPtr expr = parse_expression();
    if (expr) {
      if (match(TokenKind::Equal)) {
        ExprPtr value = parse_expression();
        step = make_unique<AssignmentStmt>(start.location, move(expr), move(value));
      } else {
        BinaryOp comp_op;
        bool is_compound = false;
        switch (peek().kind) {
          case TokenKind::PlusEqual: comp_op = BinaryOp::Add; is_compound = true; break;
          case TokenKind::MinusEqual: comp_op = BinaryOp::Subtract; is_compound = true; break;
          case TokenKind::StarEqual: comp_op = BinaryOp::Multiply; is_compound = true; break;
          case TokenKind::SlashEqual: comp_op = BinaryOp::Divide; is_compound = true; break;
          case TokenKind::PercentEqual: comp_op = BinaryOp::Remainder; is_compound = true; break;
          case TokenKind::AmpEqual: comp_op = BinaryOp::BitwiseAnd; is_compound = true; break;
          case TokenKind::PipeEqual: comp_op = BinaryOp::BitwiseOr; is_compound = true; break;
          case TokenKind::CaretEqual: comp_op = BinaryOp::BitwiseXor; is_compound = true; break;
          case TokenKind::LessLessEqual: comp_op = BinaryOp::ShiftLeft; is_compound = true; break;
          case TokenKind::GreaterGreaterEqual: comp_op = BinaryOp::ShiftRight; is_compound = true; break;
          default: break;
        }
        if (is_compound) {
          advance();  // compound op
          ExprPtr value = parse_expression();
          step = make_unique<CompoundAssignmentStmt>(start.location, comp_op, move(expr), move(value));
        } else {
          step = make_unique<ExprStmt>(start.location, move(expr));
        }
      }
    }
  }
  expect(TokenKind::RParen, "after the 'for' loop clauses");

  if (!check(TokenKind::LBrace)) {
    error_at(peek(), diag::kExpectedToken, "expected '{' to start the 'for' body");
    synchronize();
    return nullptr;
  }
  auto body = parse_block();
  return make_unique<ForStmt>(for_tok.location, move(initializer),
                              move(condition), move(step), move(body));
}

// `match subject { pattern [if condition] => value, ... }`. The subject cannot be
// a struct literal: `match Point { x: 1 } {` would read the literal as the arm
// list, so the subject is parsed with struct construction switched off.
ExprPtr Parser::parse_match() {
  const Token match_tok = advance();  // 'match'
  const bool previous_struct_init = allow_struct_init_;
  allow_struct_init_ = false;
  ExprPtr subject = parse_expression();
  allow_struct_init_ = previous_struct_init;
  if (!check(TokenKind::LBrace)) {
    error_at(peek(), diag::kExpectedToken,
             "expected '{' to open the 'match' arms");
    synchronize();
    // parse_match is called from expression context, which requires a non-null
    // node; a placeholder keeps the already-reported error from becoming a
    // null dereference in parse_postfix.
    return make_unique<IntegerLiteralExpr>(match_tok.location, 0);
  }
  advance();  // '{'

  vector<MatchArm> arms;
  while (!check(TokenKind::RBrace) && !check(TokenKind::EndOfFile)) {
    MatchArm arm;
    if (!parse_match_arm(arm)) break;
    arms.push_back(move(arm));
    if (!match(TokenKind::Comma)) break;
  }
  expect(TokenKind::RBrace, "to close the 'match' arms");
  return make_unique<MatchExpr>(match_tok.location, move(subject), move(arms));
}

PatternPtr Parser::parse_pattern_or_expression_label(TokenKind arm_delimiter,
                                                     bool reserve_colon) {
  const SpeculativeCheckpoint checkpoint = begin_speculative_parse();
  PatternPtr pattern = parse_pattern();
  if (check(TokenKind::KwIf) || check(arm_delimiter)) {
    commit_speculative_parse();
    return pattern;
  }
  restore_speculative_parse(checkpoint);
  if (reserve_colon) open_expression_colons_.push_back(delimiter_depth_);
  ExprPtr label = parse_expression();
  if (reserve_colon) open_expression_colons_.pop_back();
  auto literal = make_unique<Pattern>(PatternKind::Literal, label->location());
  literal->literal_expr = move(label);
  return literal;
}

// `match subject { pattern [if guard] => { ... } ... }` in statement position.
// An expression match used as a statement (`match value { 0 => f() };`) still
// works: when every arm is an expression this builds the same ExprStmt the
// ordinary expression path produced. Block arms are statement arms and cannot
// be mixed with expression arms.
StmtPtr Parser::parse_match_statement() {
  const Token match_tok = advance();  // 'match'
  const bool previous_struct_init = allow_struct_init_;
  allow_struct_init_ = false;
  ExprPtr subject = parse_expression();
  allow_struct_init_ = previous_struct_init;
  if (!check(TokenKind::LBrace)) {
    error_at(peek(), diag::kExpectedToken,
             "expected '{' to open the 'match' arms");
    synchronize();
    return nullptr;
  }
  advance();  // '{'

  bool saw_block = false;
  bool saw_expr = false;
  vector<MatchStmtArm> statement_arms;
  vector<MatchArm> expression_arms;
  while (!check(TokenKind::RBrace) && !check(TokenKind::EndOfFile)) {
    PatternPtr pattern =
        parse_pattern_or_expression_label(TokenKind::FatArrow, false);
    const SourceLocation pattern_location = pattern->location;
    ExprPtr guard;
    if (match(TokenKind::KwIf)) guard = parse_expression();
    if (!match(TokenKind::FatArrow)) {
      error_at(peek(), diag::kExpectedToken,
               "expected '=>' after the 'match' pattern");
      synchronize();
      break;
    }
    if (check(TokenKind::LBrace)) {
      if (saw_expr && !saw_block) {
        error_at(peek(), diag::kExpectedToken,
                 "'match' statement arms must all use '{ ... }' block bodies");
      }
      saw_block = true;
      MatchStmtArm arm;
      arm.pattern = move(pattern);
      arm.pattern_location = pattern_location;
      arm.guard = move(guard);
      arm.body = parse_block();
      statement_arms.push_back(move(arm));
      match(TokenKind::Comma);  // optional between block arms
      continue;
    }
    if (saw_block) {
      error_at(peek(), diag::kExpectedToken,
               "'match' statement arms must all use '{ ... }' block bodies");
      ExprPtr body = parse_expression();
      auto block = make_unique<BlockStmt>(body ? body->location() : pattern_location);
      if (body) block->statements().push_back(
          make_unique<ExprStmt>(body->location(), move(body)));
      MatchStmtArm arm;
      arm.pattern = move(pattern);
      arm.pattern_location = pattern_location;
      arm.guard = move(guard);
      arm.body = move(block);
      statement_arms.push_back(move(arm));
      if (!match(TokenKind::Comma)) break;
      continue;
    }
    saw_expr = true;
    MatchArm arm;
    arm.pattern_location = pattern_location;
    arm.pattern = move(pattern);
    arm.guard = move(guard);
    arm.body = parse_expression();
    if (!arm.body) break;
    expression_arms.push_back(move(arm));
    if (!match(TokenKind::Comma)) break;
  }
  expect(TokenKind::RBrace, "to close the 'match' arms");
  if (saw_block) {
    return make_unique<MatchStmt>(match_tok.location, move(subject),
                                  move(statement_arms));
  }
  expect(TokenKind::Semicolon, "after the 'match' expression statement");
  return make_unique<ExprStmt>(
      match_tok.location,
      make_unique<MatchExpr>(match_tok.location, move(subject),
                             move(expression_arms)));
}

bool Parser::parse_match_arm(MatchArm& arm) {
  // Legacy constant labels allowed arbitrary constant expressions (which Sema
  // later rejected if they were not constant). If the parsed pattern is not
  // followed by an arm delimiter, re-read the tokens as an expression label.
  PatternPtr pattern =
      parse_pattern_or_expression_label(TokenKind::FatArrow, false);
  arm.pattern_location = pattern->location;
  arm.pattern = move(pattern);

  // The guard runs after the pattern matched and its bindings are in scope, so it
  // can read the payload the pattern just bound.
  if (match(TokenKind::KwIf)) arm.guard = parse_expression();
  if (!match(TokenKind::FatArrow)) {
    error_at(peek(), diag::kExpectedToken,
             "expected '=>' after the 'match' pattern");
    synchronize();
    return false;
  }
  arm.body = parse_expression();
  return arm.body != nullptr;
}

StmtPtr Parser::parse_switch() {
  const Token switch_tok = advance();
  expect(TokenKind::LParen, "after 'switch'");
  ExprPtr subject = parse_expression();
  expect(TokenKind::RParen, "after the 'switch' subject");
  if (!check(TokenKind::LBrace)) {
    error_at(peek(), diag::kExpectedToken,
             "expected '{' to start the 'switch' body");
    synchronize();
    return nullptr;
  }
  advance();  // '{'

  vector<SwitchCase> cases;
  bool seen_default = false;
  while (!check(TokenKind::RBrace) && !check(TokenKind::EndOfFile)) {
    SwitchCase arm;
    if (!parse_switch_arm(arm, seen_default)) break;
    cases.push_back(move(arm));
  }
  expect(TokenKind::RBrace, "to close the 'switch' body");
  return make_unique<SwitchStmt>(switch_tok.location, move(subject), move(cases));
}

bool Parser::parse_switch_arm(SwitchCase& arm, bool& seen_default) {
  if (match(TokenKind::KwDefault)) {
    if (seen_default)
      error_at(previous(), diag::kUnexpectedToken,
               "this 'switch' already has a 'default' arm");
    seen_default = true;
    arm.is_default = true;
    expect(TokenKind::Colon, "after 'default'");
  } else if (match(TokenKind::KwCase)) {
    if (check(TokenKind::Colon)) {
      error_at(peek(), diag::kExpectedToken, "expected a pattern after 'case'");
    } else {
      // A legacy constant expression label (for example `case step()? + 1:`)
      // was parsed as an expression and checked for constness by Sema. When the
      // pattern parse stops before the arm's `:` or `if`, re-read it that way.
      PatternPtr pattern =
          parse_pattern_or_expression_label(TokenKind::Colon, true);
      arm.pattern_location = pattern->location;
      arm.pattern = move(pattern);
      if (match(TokenKind::KwIf)) arm.guard = parse_expression();
    }
    expect(TokenKind::Colon, "after the 'case' pattern");
  } else {
    error_at(peek(), diag::kExpectedToken,
             "expected 'case' or 'default' in the 'switch' body, found " +
                 describe_token(peek()));
    synchronize();
    return false;
  }

  // Every arm is a block, so its bindings are its own and its `defer`s run when
  // control leaves that arm rather than when the switch ends.
  if (!check(TokenKind::LBrace)) {
    error_at(peek(), diag::kExpectedToken,
             "expected '{' to start this arm; a 'switch' arm is its own scope");
    synchronize();
    return false;
  }
  arm.body = parse_block();
  return true;
}

StmtPtr Parser::parse_break() {
  const Token tok = advance();
  expect(TokenKind::Semicolon, "after 'break'");
  return make_unique<BreakStmt>(tok.location);
}

StmtPtr Parser::parse_continue() {
  const Token tok = advance();
  expect(TokenKind::Semicolon, "after 'continue'");
  return make_unique<ContinueStmt>(tok.location);
}

vector<ExprPtr> Parser::parse_argument_list() {
  vector<ExprPtr> arguments;
  if (check(TokenKind::RParen)) return arguments;
  do {
    if (check(TokenKind::RParen)) break;
    arguments.push_back(parse_expression());
  } while (match(TokenKind::Comma));
  return arguments;
}

ExprPtr Parser::parse_expression() { return parse_conditional(); }

bool Parser::question_opens_branch() const {
  // `?` closes an expression when what follows it already ends or continues the
  // expression: `r?;`, `f(r?)`, `r? + 1`, `r?.field`. Anything else is the start
  // of a true branch, which is confirmed by finding the `:` that pairs with it
  // before the enclosing expression can end.
  switch (peek(1).kind) {
    case TokenKind::Semicolon:
    case TokenKind::Comma:
    case TokenKind::RParen:
    case TokenKind::RBracket:
    case TokenKind::RBrace:
    case TokenKind::Colon:
    case TokenKind::Dot:
    case TokenKind::EndOfFile:
    // Operators that can only continue an expression: none of them can begin the
    // true branch, so `r? > 0` and `r? == x` propagate.
    case TokenKind::EqualEqual:
    case TokenKind::BangEqual:
    case TokenKind::Less:
    case TokenKind::LessEqual:
    case TokenKind::Greater:
    case TokenKind::GreaterEqual:
    case TokenKind::LessLess:
    case TokenKind::GreaterGreater:
    case TokenKind::AmpAmp:
    case TokenKind::PipePipe:
    case TokenKind::Pipe:
    case TokenKind::Caret:
    case TokenKind::KwAs:
    // A branch value cannot start with another `?`, so the first one in
    // `a? ? b : c` is a propagation.
    case TokenKind::Question:
      return false;
    default:
      break;
  }
  // A conditional needs a `:` of its own. A `case` label or an enclosing
  // conditional at the same delimiter level has already reserved one, so this
  // `?` may only open a branch once the scan finds more colons than those
  // reserved. Otherwise the colon it reaches is the enclosing construct's and
  // this `?` is a propagation: `cond ? f()? + 1 : 2` propagates `f()`.
  std::size_t reserved = 0;
  for (std::size_t depth : open_expression_colons_)
    if (depth == delimiter_depth_) ++reserved;

  int depth = 0;
  std::size_t colons = 0;
  for (std::size_t offset = 1; position_ + offset < tokens_.size(); ++offset) {
    const TokenKind kind = peek(offset).kind;
    switch (kind) {
      case TokenKind::LParen:
      case TokenKind::LBracket:
        ++depth;
        break;
      case TokenKind::LBrace:
        // `{` after a `:` opens the scope a case label ends at, so the label
        // expression cannot continue into it. Any other `{` is a struct
        // literal and takes part in the expression.
        if (depth == 0 && peek(offset - 1).kind == TokenKind::Colon) {
          return false;
        }
        ++depth;
        break;
      case TokenKind::RParen:
      case TokenKind::RBracket:
      case TokenKind::RBrace:
        if (depth == 0) return false;
        --depth;
        break;
      case TokenKind::Colon:
        if (depth == 0 && ++colons > reserved) return true;
        break;
      case TokenKind::Semicolon:
      case TokenKind::Comma:
      case TokenKind::EndOfFile:
        if (depth == 0) return false;
        break;
      default:
        break;
    }
  }
  return false;
}

ExprPtr Parser::parse_conditional() {
  ExprPtr condition = parse_logical_or();
  if (!condition) return condition;
  if (!check(TokenKind::Question) || !question_opens_branch()) return condition;
  const Token question = advance();
  // While the true branch is parsed, the `:` that closes it is reserved: an
  // inner `?` may not claim it unless it has a colon of its own first.
  open_expression_colons_.push_back(delimiter_depth_);
  ExprPtr then_value = parse_expression();
  open_expression_colons_.pop_back();
  expect(TokenKind::Colon, "before the false branch of the conditional");
  ExprPtr else_value = parse_expression();
  return make_unique<ConditionalExpr>(question.location, move(condition),
                                      move(then_value), move(else_value));
}

ExprPtr Parser::parse_logical_or() {
  ExprPtr lhs = parse_logical_and();
  while (check(TokenKind::PipePipe)) {
    const Token op_tok = advance();
    ExprPtr rhs = parse_logical_and();
    lhs = make_unique<BinaryExpr>(op_tok.location, BinaryOp::LogicalOr, move(lhs),
                                       move(rhs));
  }
  return lhs;
}

ExprPtr Parser::parse_logical_and() {
  ExprPtr lhs = parse_bitwise_or();
  while (check(TokenKind::AmpAmp)) {
    const Token op_tok = advance();
    ExprPtr rhs = parse_bitwise_or();
    lhs = make_unique<BinaryExpr>(op_tok.location, BinaryOp::LogicalAnd, move(lhs),
                                       move(rhs));
  }
  return lhs;
}

ExprPtr Parser::parse_bitwise_or() {
  ExprPtr lhs = parse_bitwise_xor();
  while (check(TokenKind::Pipe)) {
    const Token op_tok = advance();
    ExprPtr rhs = parse_bitwise_xor();
    lhs = make_unique<BinaryExpr>(op_tok.location, BinaryOp::BitwiseOr, move(lhs),
                                       move(rhs));
  }
  return lhs;
}

ExprPtr Parser::parse_bitwise_xor() {
  ExprPtr lhs = parse_bitwise_and();
  while (check(TokenKind::Caret)) {
    const Token op_tok = advance();
    ExprPtr rhs = parse_bitwise_and();
    lhs = make_unique<BinaryExpr>(op_tok.location, BinaryOp::BitwiseXor, move(lhs),
                                       move(rhs));
  }
  return lhs;
}

ExprPtr Parser::parse_bitwise_and() {
  ExprPtr lhs = parse_equality();
  while (check(TokenKind::Amp)) {
    const Token op_tok = advance();
    ExprPtr rhs = parse_equality();
    lhs = make_unique<BinaryExpr>(op_tok.location, BinaryOp::BitwiseAnd, move(lhs),
                                       move(rhs));
  }
  return lhs;
}

ExprPtr Parser::parse_equality() {
  ExprPtr lhs = parse_relational();
  while (true) {
    BinaryOp op = BinaryOp::Equal;
    SourceLocation location;
    if (check(TokenKind::EqualEqual) || check(TokenKind::BangEqual)) {
      const Token op_tok = advance();
      op = op_tok.kind == TokenKind::EqualEqual ? BinaryOp::Equal : BinaryOp::NotEqual;
      location = op_tok.location;
    } else if (check(TokenKind::Identifier) && peek().text == "is") {
      const auto is_null_word = [&](std::size_t offset) {
        const std::string& text = peek(offset).text;
        if (peek(offset).kind != TokenKind::Identifier) return false;
        return text == "NULL" || text == "null" || text == "nullptr" ||
               text == "nullptr_t";
      };
      const bool null_comparison =
          is_null_word(1) ||
          (peek(1).kind == TokenKind::Identifier && peek(1).text == "not" &&
           is_null_word(2));
      const TokenKind after_is = peek(1).kind;
      const bool starts_pattern =
          after_is == TokenKind::Identifier || is_type_keyword(after_is) ||
          after_is == TokenKind::LParen || after_is == TokenKind::LBracket ||
          after_is == TokenKind::IntegerLiteral ||
          after_is == TokenKind::FloatLiteral ||
          after_is == TokenKind::CharLiteral ||
          after_is == TokenKind::StringLiteral ||
          after_is == TokenKind::KwTrue || after_is == TokenKind::KwFalse ||
          ((after_is == TokenKind::Minus || after_is == TokenKind::Plus) &&
           (peek(2).kind == TokenKind::IntegerLiteral ||
            peek(2).kind == TokenKind::FloatLiteral));
      if (!null_comparison && starts_pattern) {
        // `value is Option.Some(Config conf)`: the right side is a pattern, so
        // the test is built here rather than through parse_relational.
        const Token is_tok = advance();
        PatternPtr pattern = parse_pattern();
        return make_unique<IsExpr>(is_tok.location, move(lhs),
                                   move(pattern));
      }
      // §8.7: `is NULL` and `is not NULL` are readable null comparisons. They lower
      // to ordinary equality, so pointer operand rules are shared with `==`.
      const Token is_tok = advance();
      bool negated = false;
      if (check(TokenKind::Identifier) && peek().text == "not") {
        advance();
        negated = true;
      }
      op = negated ? BinaryOp::NotEqual : BinaryOp::Equal;
      location = is_tok.location;
    } else {
      break;
    }
    ExprPtr rhs = parse_relational();
    lhs = make_unique<BinaryExpr>(location, op, move(lhs), move(rhs));
  }
  return lhs;
}

ExprPtr Parser::parse_relational() {
  ExprPtr lhs = parse_shift();
  while (check(TokenKind::Less) || check(TokenKind::LessEqual) ||
         check(TokenKind::Greater) || check(TokenKind::GreaterEqual)) {
    const Token op_tok = advance();
    BinaryOp op = BinaryOp::Less;
    switch (op_tok.kind) {
      case TokenKind::Less: op = BinaryOp::Less; break;
      case TokenKind::LessEqual: op = BinaryOp::LessEqual; break;
      case TokenKind::Greater: op = BinaryOp::Greater; break;
      case TokenKind::GreaterEqual: op = BinaryOp::GreaterEqual; break;
      default: break;
    }
    ExprPtr rhs = parse_shift();
    lhs = make_unique<BinaryExpr>(op_tok.location, op, move(lhs), move(rhs));
  }
  return lhs;
}

ExprPtr Parser::parse_shift() {
  ExprPtr lhs = parse_additive();
  while (check(TokenKind::LessLess) || check(TokenKind::GreaterGreater)) {
    const Token op_tok = advance();
    const BinaryOp op =
        op_tok.kind == TokenKind::LessLess ? BinaryOp::ShiftLeft : BinaryOp::ShiftRight;
    ExprPtr rhs = parse_additive();
    lhs = make_unique<BinaryExpr>(op_tok.location, op, move(lhs), move(rhs));
  }
  return lhs;
}

ExprPtr Parser::parse_additive() {
  ExprPtr lhs = parse_multiplicative();
  while (check(TokenKind::Plus) || check(TokenKind::Minus)) {
    const Token op_tok = advance();
    const BinaryOp op = op_tok.kind == TokenKind::Plus ? BinaryOp::Add : BinaryOp::Subtract;
    ExprPtr rhs = parse_multiplicative();
    lhs = make_unique<BinaryExpr>(op_tok.location, op, move(lhs), move(rhs));
  }
  return lhs;
}

ExprPtr Parser::parse_multiplicative() {
  ExprPtr lhs = parse_cast();
  while (check(TokenKind::Star) || check(TokenKind::Slash) || check(TokenKind::Percent)) {
    const Token op_tok = advance();
    const BinaryOp op = op_tok.kind == TokenKind::Star    ? BinaryOp::Multiply
                        : op_tok.kind == TokenKind::Slash ? BinaryOp::Divide
                                                          : BinaryOp::Remainder;
    ExprPtr rhs = parse_cast();
    lhs = make_unique<BinaryExpr>(op_tok.location, op, move(lhs), move(rhs));
  }
  return lhs;
}

ExprPtr Parser::parse_cast() {
  ExprPtr lhs = parse_unary();
  while (check(TokenKind::KwAs)) {
    const Token as_tok = advance();
    const bool previous_cast_star = cast_type_star_is_operator_;
    cast_type_star_is_operator_ = true;
    const Type target = parse_type_annotation();
    cast_type_star_is_operator_ = previous_cast_star;
    lhs = make_unique<CastExpr>(as_tok.location, move(lhs), target);
  }
  // Exponentiation binds tighter than a cast's source but looser than a cast
  // itself, so `x as int ** 2` is `(x as int) ** 2` rather than an error.
  if (check(TokenKind::StarStar)) {
    const Token op_tok = advance();
    lhs = make_unique<BinaryExpr>(op_tok.location, BinaryOp::Exponentiate,
                                  move(lhs), parse_unary());
  }
  return lhs;
}

ExprPtr Parser::parse_unary() {
  if (at_parse_depth_limit()) {
    report_parse_depth_limit();
    // A placeholder keeps the caller's expression construction from seeing a
    // null operand while the recursion unwinds.
    return make_unique<IntegerLiteralExpr>(peek().location, 0);
  }
  DepthGuard depth_guard(*this);
  // `await <expr>` suspends the enclosing `async` function after the expression
  // has been evaluated; it binds like the other prefix operators.
  if (check(TokenKind::KwAwait)) {
    const Token op_tok = advance();
    return make_unique<AwaitExpr>(op_tok.location, parse_unary());
  }
  // `propagate value` returns from the enclosing function when the operand is
  // the failure variant of a Result or Option. It binds like the other prefix
  // operators, so `propagate load() + 1` propagates the call, then adds one.
  if (check(TokenKind::KwPropagate)) {
    const Token op_tok = advance();
    return make_unique<PropagateExpr>(op_tok.location, parse_unary());
  }
  // `launch fn(args...)` / `launch_io fn(args...)` spawns an async task on the
  // CPU or I/O worker pool and produces a typed `Task<T>` handle.
  if (check(TokenKind::Identifier) &&
      (peek().text == "launch" || peek().text == "launch_io") &&
      peek(1).kind == TokenKind::Identifier) {
    size_t look = 2;
    while (peek(look).kind == TokenKind::Dot &&
           peek(look + 1).kind == TokenKind::Identifier) {
      look += 2;
    }
    if (peek(look).kind == TokenKind::LParen) {
      const Token kw = advance();
      const bool io_pool = (kw.text == "launch_io");
      ExprPtr inner = parse_primary();
      if (inner && inner->kind() == Expr::Kind::Call) {
        return make_unique<LaunchExpr>(
            kw.location,
            unique_ptr<CallExpr>(static_cast<CallExpr*>(inner.release())),
            io_pool);
      }
      error_at(kw, diag::kExpectedToken,
               "expected a function call after '" + kw.text + "'");
      return inner;
    }
  }
  // `readonly source` marks the source of a source-aware readonly declaration.
  // It is a contextual prefix: `readonly` followed by a variable name. A bare
  // identifier named `readonly` followed by an operator remains an ordinary name.
  if (check(TokenKind::Identifier) && peek().text == "readonly" &&
      peek(1).kind == TokenKind::Identifier) {
    const Token keyword = advance();
    ExprPtr operand = parse_unary();
    return make_unique<ReadonlyExpr>(keyword.location, move(operand));
  }
  // `&` and `*` are unary only in prefix position; `a & b` and `a * b` are handled
  // by the binary levels, which never reach this function for their operators.
  if (check(TokenKind::PlusPlus) || check(TokenKind::MinusMinus)) {
    const Token op_tok = advance();
    const UnaryOp op = op_tok.kind == TokenKind::PlusPlus ? UnaryOp::PreIncrement
                                                          : UnaryOp::PreDecrement;
    return make_unique<UnaryExpr>(op_tok.location, op, parse_unary());
  }
  if (check(TokenKind::Amp)) {
    const Token op_tok = advance();
    return make_unique<UnaryExpr>(op_tok.location, UnaryOp::AddressOf, parse_unary());
  }
  if (check(TokenKind::StarStar)) {
    // `**pp` lexes as the exponentiation token before the parser can see two
    // stars, so nested dereference is recognised here. In prefix position there is
    // no left operand for exponentiation, which makes the reading unambiguous.
    const Token op_tok = advance();
    ExprPtr inner = parse_unary();
    ExprPtr first = make_unique<UnaryExpr>(op_tok.location, UnaryOp::Dereference, move(inner));
    return make_unique<UnaryExpr>(op_tok.location, UnaryOp::Dereference, move(first));
  }
  if (check(TokenKind::Star)) {
    const Token op_tok = advance();
    return make_unique<UnaryExpr>(op_tok.location, UnaryOp::Dereference, parse_unary());
  }
  if (check(TokenKind::Minus)) {
    const Token op_tok = advance();
    return make_unique<UnaryExpr>(op_tok.location, UnaryOp::Negate, parse_unary());
  }
  if (check(TokenKind::Plus)) {
    const Token op_tok = advance();
    return make_unique<UnaryExpr>(op_tok.location, UnaryOp::Plus, parse_unary());
  }
  if (check(TokenKind::Bang)) {
    const Token op_tok = advance();
    return make_unique<UnaryExpr>(op_tok.location, UnaryOp::LogicalNot, parse_unary());
  }
  if (check(TokenKind::Tilde)) {
    const Token op_tok = advance();
    return make_unique<UnaryExpr>(op_tok.location, UnaryOp::BitwiseNot, parse_unary());
  }
  return parse_exponentiation();
}

ExprPtr Parser::parse_exponentiation() {
  ExprPtr lhs = parse_postfix();
  if (check(TokenKind::StarStar)) {
    const Token op_tok = advance();
    ExprPtr rhs = parse_unary();
    lhs = make_unique<BinaryExpr>(op_tok.location, BinaryOp::Exponentiate, move(lhs),
                                       move(rhs));
  }
  return lhs;
}

ExprPtr Parser::parse_postfix() {
  ExprPtr expr = parse_primary();
  while (true) {
    if (match(TokenKind::LBracket)) {
      ExprPtr index = parse_expression();
      expect(TokenKind::RBracket, "to close array index");
      expr = make_unique<IndexExpr>(expr->location(), move(expr), move(index));
    } else if (match(TokenKind::LParen)) {
      vector<ExprPtr> arguments = parse_argument_list();
      expect(TokenKind::RParen, "to close the call");
      expr = make_unique<CallExpr>(expr->location(), move(expr), move(arguments));
    } else if (match(TokenKind::PlusPlus)) {
      expr = make_unique<UnaryExpr>(expr->location(), UnaryOp::PostIncrement,
                                    move(expr));
    } else if (match(TokenKind::MinusMinus)) {
      expr = make_unique<UnaryExpr>(expr->location(), UnaryOp::PostDecrement,
                                    move(expr));
    } else if (check(TokenKind::Question) && !question_opens_branch()) {
      advance();  // '?'
      // `value?` is one token rather than a keyword-and-block: the operand is the
      // Result being propagated. It parses as a call so the checker and the
      // builder see it in the shape they already handle, with no new node kind.
      vector<ExprPtr> propagated;
      const SourceLocation location = expr->location();
      propagated.push_back(move(expr));
      expr = make_unique<CallExpr>(location, "result.propagate",
                                   move(propagated));
    } else if (match(TokenKind::Dot) || match(TokenKind::ColonColon)) {
      const Token mem_tok = peek();
      if (check(TokenKind::IntegerLiteral)) {
        advance();
        expr = make_unique<MemberAccessExpr>(
            expr->location(), move(expr), "", static_cast<int>(mem_tok.integer_value));
      } else if (check(TokenKind::Identifier) ||
                 (check(TokenKind::KwVar) && peek(1).kind == TokenKind::LParen)) {
        advance();
        size_t method_after_greater = 0;
        const bool method_has_type_args =
            check(TokenKind::Less) &&
            lookahead_generic_expr_args(0, method_after_greater) &&
            peek(method_after_greater).kind == TokenKind::LParen;
        if (method_has_type_args || check(TokenKind::LParen)) {
          // A call written after a value is an operation on that value, so the
          // expression stays the call's receiver: `divide(1, 0).is_err()` needs no
          // intermediate binding.
          vector<Type> method_type_args;
          if (method_has_type_args)
            method_type_args = parse_generic_type_arguments();
          expect(TokenKind::LParen, "to open the call");
          vector<ExprPtr> arguments = parse_argument_list();
          expect(TokenKind::RParen, "to close the call");
          auto call = make_unique<CallExpr>(expr->location(), move(expr), mem_tok.text,
                                            move(arguments));
          if (method_has_type_args)
            call->set_method_type_arguments(move(method_type_args));
          expr = move(call);
        } else {
          expr = make_unique<MemberAccessExpr>(
              expr->location(), move(expr), mem_tok.text, -1);
        }
      } else {
        error_at(mem_tok, diag::kExpectedToken, "expected member name or tuple index after '.'");
        break;
      }
    } else {
      break;
    }
  }
  return expr;
}

ExprPtr Parser::parse_array_literal() {
  const Token open = advance();  // '['
  vector<ExprPtr> elements;
  if (!check(TokenKind::RBracket)) {
    do {
      if (check(TokenKind::RBracket)) break;
      elements.push_back(parse_expression());
    } while (match(TokenKind::Comma));
  }
  expect(TokenKind::RBracket, "to close array literal");
  return make_unique<ArrayLiteralExpr>(open.location, move(elements));
}

ExprPtr Parser::parse_struct_init(string struct_name, SourceLocation location) {
  expect(TokenKind::LBrace, "to open struct initializer");
  if (match(TokenKind::RBrace)) {
    return make_unique<StructInitExpr>(location, move(struct_name),
                                       vector<ExprPtr>{});
  }

  if (check(TokenKind::Identifier) && peek(1).kind == TokenKind::Colon) {
    vector<pair<string, ExprPtr>> field_inits;
    do {
      if (check(TokenKind::RBrace)) break;
      if (!check(TokenKind::Identifier)) {
        error_at(peek(), diag::kExpectedToken, "expected field name in struct initializer");
        break;
      }
      Token field_tok = advance();
      expect(TokenKind::Colon, "after field name");
      ExprPtr init_expr = parse_expression();
      field_inits.push_back({field_tok.text, move(init_expr)});
    } while (match(TokenKind::Comma));
    expect(TokenKind::RBrace, "to close struct initializer");
    return make_unique<StructInitExpr>(location, move(struct_name),
                                       move(field_inits));
  } else {
    vector<ExprPtr> positional_inits;
    do {
      if (check(TokenKind::RBrace)) break;
      positional_inits.push_back(parse_expression());
    } while (match(TokenKind::Comma));
    expect(TokenKind::RBrace, "to close struct initializer");
    return make_unique<StructInitExpr>(location, move(struct_name),
                                       move(positional_inits));
  }
}

// `fn (a: int, b: int) -> int { ... }` or `fn (int a, int b) -> int { ... }`.
// Parsing stops at the node: the parameter list, the return type and the block
// are what the source said, and turning them into a function with a captured
// environment is semantic analysis' decision.
ExprPtr Parser::parse_closure() {
  const Token fn_token = advance();  // 'fn'
  expect(TokenKind::LParen, "after 'fn'");
  vector<Parameter> parameters;
  if (!check(TokenKind::RParen)) {
    do {
      if (check(TokenKind::RParen)) break;
      Parameter parameter;
      if (check(TokenKind::Identifier) && peek(1).kind == TokenKind::Colon) {
        const Token name = advance();
        advance();  // ':'
        parameter.name = name.text;
        parameter.location = name.location;
        parameter.type = parse_type_annotation();
      } else {
        const Token start = peek();
        parameter.type = parse_type_annotation();
        const Token name = expect(TokenKind::Identifier, "to name the closure parameter");
        parameter.name = name.text;
        parameter.location = start.location;
      }
      parameters.push_back(move(parameter));
    } while (match(TokenKind::Comma));
  }
  expect(TokenKind::RParen, "to close the closure parameter list");
  Type return_type = Type::error();
  if (match(TokenKind::Arrow)) return_type = parse_type_annotation();
  if (!check(TokenKind::LBrace)) {
    error_at(peek(), diag::kClosureNotLowered,
             "a closure body must be a block: 'fn (a: int) -> int { ... }'");
    return make_unique<ClosureExpr>(fn_token.location, move(parameters),
                                    return_type, nullptr);
  }
  auto body = parse_block();
  return make_unique<ClosureExpr>(fn_token.location, move(parameters), return_type,
                                  move(body));
}

// `|a: int, b: int| -> int { ... }` or `|| -> int { ... }`.
ExprPtr Parser::parse_pipe_closure() {
  const Token start = advance();  // '|' or '||'
  vector<Parameter> parameters;
  if (start.kind == TokenKind::Pipe && !check(TokenKind::Pipe)) {
    do {
      if (check(TokenKind::Pipe)) break;
      Parameter parameter;
      if (check(TokenKind::Identifier) && peek(1).kind == TokenKind::Colon) {
        const Token name = advance();
        advance();  // ':'
        parameter.name = name.text;
        parameter.location = name.location;
        parameter.type = parse_type_annotation();
      } else {
        const Token param_start = peek();
        parameter.type = parse_type_annotation();
        const Token name = expect(TokenKind::Identifier, "to name the closure parameter");
        parameter.name = name.text;
        parameter.location = param_start.location;
      }
      parameters.push_back(move(parameter));
    } while (match(TokenKind::Comma));
  }
  if (start.kind == TokenKind::Pipe) {
    expect(TokenKind::Pipe, "to close the closure parameter list");
  }
  Type return_type = Type::error();
  if (match(TokenKind::Arrow)) return_type = parse_type_annotation();
  if (!check(TokenKind::LBrace)) {
    error_at(peek(), diag::kClosureNotLowered,
             "a closure body must be a block: '|a: int| -> int { ... }'");
    return make_unique<ClosureExpr>(start.location, move(parameters),
                                    return_type, nullptr);
  }
  auto body = parse_block();
  return make_unique<ClosureExpr>(start.location, move(parameters), return_type,
                                  move(body));
}

// `attempt <expr> fetch_error { ... }`, `attempt { ... } fetch_error { ... }`, or a
// bare `attempt <expr>` that bubbles to the enclosing group. The subject ends where
// `fetch_error` starts: it is a contextual keyword, so it never continues an
// expression.
ExprPtr Parser::parse_attempt(const Token& attempt_token) {
  if (check(TokenKind::LBrace)) {
    auto body = parse_block();
    if (!(check(TokenKind::Identifier) && peek().text == "fetch_error")) {
      error_at(peek(), diag::kExpectedToken,
               "expected 'fetch_error' after a grouped 'attempt' block");
      return make_unique<AttemptExpr>(attempt_token.location, move(body),
                                      vector<AttemptArm>{});
    }
    advance();  // 'fetch_error'
    return make_unique<AttemptExpr>(attempt_token.location, move(body),
                                    parse_fetch_error_arms());
  }
  ExprPtr subject = parse_expression();
  if (!(check(TokenKind::Identifier) && peek().text == "fetch_error")) {
    // No handler here: the error bubbles to the enclosing grouped attempt.
    return make_unique<AttemptExpr>(attempt_token.location, move(subject));
  }
  advance();  // 'fetch_error'
  return make_unique<AttemptExpr>(attempt_token.location, move(subject),
                                  parse_fetch_error_arms());
}

// `{ error_type A OR B: ... }` - the handler list both attempt forms share.
vector<AttemptArm> Parser::parse_fetch_error_arms() {
  expect(TokenKind::LBrace, "to open the 'fetch_error' arms");
  vector<AttemptArm> arms;
  while (!check(TokenKind::RBrace) && !check(TokenKind::EndOfFile)) {
    if (!(check(TokenKind::Identifier) && peek().text == "error_type")) {
      error_at(peek(), diag::kExpectedToken,
               "expected 'error_type' in the 'fetch_error' block");
      break;
    }
    const Token arm_token = advance();  // 'error_type'
    AttemptArm arm;
    arm.location = arm_token.location;
    if (check(TokenKind::KwDefault)) {
      advance();
      arm.is_default = true;
    } else {
      while (true) {
        const Token variant =
            expect(TokenKind::Identifier, "an error variant after 'error_type'");
        arm.variants.push_back(variant.text);
        if (check(TokenKind::Identifier) && peek().text == "OR") {
          advance();
          continue;
        }
        break;
      }
    }
    if (check(TokenKind::LBrace)) {
      arm.body = parse_block();
    } else {
      expect(TokenKind::Colon, "after the error_type arm");
      arm.body = parse_statement();
    }
    arms.push_back(move(arm));
  }
  expect(TokenKind::RBrace, "to close the 'fetch_error' block");
  return arms;
}

// `resolve <expr>;`: the value a grouped attempt produces on this path.
StmtPtr Parser::parse_resolve() {
  const Token token = advance();  // 'resolve'
  ExprPtr value = parse_expression();
  expect(TokenKind::Semicolon, "after the 'resolve' value");
  return make_unique<ResolveStmt>(token.location, move(value));
}

// `fallback <expr>;`: the value this arm contributes to the enclosing attempt.
StmtPtr Parser::parse_fallback() {
  const Token token = advance();  // 'fallback'
  ExprPtr value = parse_expression();
  expect(TokenKind::Semicolon, "after the 'fallback' value");
  return make_unique<FallbackStmt>(token.location, move(value));
}

ExprPtr Parser::parse_primary() {
  const Token token = peek();
  switch (token.kind) {
    case TokenKind::IntegerLiteral:
      advance();
      return make_unique<IntegerLiteralExpr>(
          token.location, token.integer_value, token.suffix, /*null_pointer=*/false,
          token.exceeds_signed_range);
    case TokenKind::FloatLiteral:
      advance();
      return make_unique<FloatLiteralExpr>(token.location, token.float_value, token.suffix);
    case TokenKind::CharLiteral:
      advance();
      return make_unique<CharLiteralExpr>(token.location, token.char_value);
    case TokenKind::StringLiteral:
      advance();
      return make_unique<StringLiteralExpr>(token.location, token.string_value);
    case TokenKind::KwTrue:
      advance();
      return make_unique<BoolLiteralExpr>(token.location, true);
    case TokenKind::KwMatch:
      return parse_match();
    case TokenKind::KwFn:
      return parse_closure();
    case TokenKind::Pipe:
    case TokenKind::PipePipe:
      return parse_pipe_closure();
    case TokenKind::KwFalse:
      advance();
      return make_unique<BoolLiteralExpr>(token.location, false);
    case TokenKind::LBracket: {
      const bool prev = allow_struct_init_;
      allow_struct_init_ = true;
      ExprPtr array = parse_array_literal();
      allow_struct_init_ = prev;
      return array;
    }
    case TokenKind::KwString: {
      // `string` is a type keyword, so `string.from_int(1)` cannot reach the
      // identifier path. A qualified call is unambiguous - no string value has a
      // member that is called with this spelling - so it names a text builtin.
      if (peek(1).kind == TokenKind::Dot &&
          peek(2).kind == TokenKind::Identifier &&
          peek(3).kind == TokenKind::LParen) {
        advance();  // 'string'
        advance();  // '.'
        const Token member = advance();
        advance();  // '('
        vector<ExprPtr> arguments = parse_argument_list();
        expect(TokenKind::RParen, "to close the qualified call");
        return make_unique<CallExpr>(token.location, "string." + member.text,
                                     move(arguments));
      }
      break;
    }
    case TokenKind::KwPrint: {
      advance();
      expect(TokenKind::LParen, "after 'print'");
      vector<ExprPtr> arguments = parse_argument_list();
      expect(TokenKind::RParen, "to close the 'print' call");
      return make_unique<CallExpr>(token.location, "print", move(arguments));
    }
    case TokenKind::Identifier: {
      advance();
      // S2: `capability.use runtime(token, "op", resource[, ttl])` selects
      // explicit runtime-mediated authority. It desugars to the ordinary
      // stdlib call `capability.use_runtime` with TTL -1 when omitted.
      if (token.text == "capability" && check(TokenKind::Dot) &&
          peek(1).kind == TokenKind::Identifier && peek(1).text == "use" &&
          peek(2).kind == TokenKind::Identifier && peek(2).text == "runtime" &&
          peek(3).kind == TokenKind::LParen) {
        advance();  // '.'
        advance();  // 'use'
        advance();  // 'runtime'
        advance();  // '('
        vector<ExprPtr> arguments = parse_argument_list();
        expect(TokenKind::RParen, "to close 'capability.use runtime(...)'");
        if (arguments.size() == 3) {
          arguments.push_back(make_unique<UnaryExpr>(
              token.location, UnaryOp::Negate,
              make_unique<IntegerLiteralExpr>(token.location, 1, "int64")));
        }
        auto desugared = make_unique<CallExpr>(
            token.location, "capability.use_runtime", move(arguments));
        desugared->set_synthesized();
        return desugared;
      }
      // Inside `ensure` and `invariant` clauses, `old(expr)` captures the
      // verification state at the contract entry point. It is recognized only
      // when immediately called; elsewhere `old` stays an ordinary identifier.
      if (allow_old_expression_ && token.text == "old" &&
          check(TokenKind::LParen)) {
        advance();  // '('
        ExprPtr operand = parse_expression();
        expect(TokenKind::RParen, "to close 'old(...)'");
        return make_unique<OldExpr>(token.location, move(operand));
      }
      // Inside `ensure`, `result` names the returned value of the current
      // return path. Outside postconditions it remains an ordinary identifier.
      if (allow_result_expression_ && token.text == "result") {
        return make_unique<ResultExpr>(token.location);
      }
      if (token.text == "attempt" && !check(TokenKind::LParen) &&
          !check(TokenKind::Dot))
        return parse_attempt(token);
      // Type-introspection builtins take a type in angle-free call syntax:
      // `sizeof(T)`, `alignof(T)`, `type_name(T)`, and the `is_*_type(T)`
      // predicates. The argument is a written type, resolved by the checker.
      const bool is_type_introspection =
          token.text == "sizeof" || token.text == "alignof" ||
          token.text == "type_name" || token.text == "is_integer_type" ||
          token.text == "is_float_type" || token.text == "is_bool_type" ||
          token.text == "is_pointer_type" || token.text == "is_array_type" ||
          token.text == "is_struct_type" || token.text == "is_enum_type" ||
          token.text == "is_unsigned_type";
      if (is_type_introspection && check(TokenKind::LParen)) {
        advance();  // '('
        Type measured = parse_type_annotation();
        expect(TokenKind::RParen, "to close '" + token.text + "'");
        return make_unique<CallExpr>(token.location, token.text, vector<ExprPtr>{},
                                     std::move(measured));
      }
      // `drop.in_place<T>(&value)` names the element type at the call, the way a
      // typed allocation does: the teardown runs T's destructor, and only the call
      // site knows which T this copy of a generic body stands for.
      if (token.text == "drop" && check(TokenKind::Dot) &&
          peek(1).kind == TokenKind::Identifier && peek(1).text == "in_place" &&
          peek(2).kind == TokenKind::Less) {
        advance();  // '.'
        const Token operation = advance();
        advance();  // '<'
        Type element_type = parse_type_annotation();
        expect(TokenKind::Greater, "after the element type to drop in place");
        expect(TokenKind::LParen, "after 'drop.in_place<T>'");
        vector<ExprPtr> arguments = parse_argument_list();
        expect(TokenKind::RParen, "to close 'drop.in_place<T>'");
        return make_unique<CallExpr>(token.location,
                                     token.text + "." + operation.text,
                                     move(arguments), element_type);
      }
      if ((token.text == "memory" || token.text == "array") && check(TokenKind::Dot) &&
          peek(1).kind == TokenKind::Identifier &&
          (peek(1).text == "allocate" || peek(1).text == "manual_allocate" ||
           peek(1).text == "reallocate" ||
           peek(1).text == "secure_allocate" ||
           peek(1).text == "secure_duplicate" ||
           peek(1).text == "shared_allocate" ||
           peek(1).text == "dynamic_array" ||
           peek(1).text == "owned_array" ||
           peek(1).text == "owned_array_aligned" ||
           peek(1).text == "owned_soa" ||
           peek(1).text == "array_view" ||
           peek(1).text == "array_view_mut" ||
           peek(1).text == "mapped_read" || peek(1).text == "mapped_write") &&
          peek(2).kind == TokenKind::Less) {
        advance();  // '.'
        const Token operation = advance();
        advance();  // '<'
        Type allocated_type = parse_type_annotation();
        expect(TokenKind::Greater, "after the allocated element type");
        expect(TokenKind::LParen, "after the typed memory allocation operation");
        vector<ExprPtr> arguments = parse_argument_list();
        expect(TokenKind::RParen, "to close the typed memory allocation operation");
        return make_unique<CallExpr>(token.location,
                                     token.text + "." + operation.text,
                                     move(arguments), allocated_type);
      }
      // `channel.create<int>(capacity)` and `stream.create<int>(capacity)` name
      // the element type at the call, the way a typed allocation does.
      if ((token.text == "channel" || token.text == "stream") &&
          peek().kind == TokenKind::Dot &&
          peek(1).kind == TokenKind::Identifier && peek(1).text == "create" &&
          peek(2).kind == TokenKind::Less) {
        advance();  // '.'
        const Token operation = advance();
        advance();  // '<'
        Type element_type = parse_type_annotation();
        expect(TokenKind::Greater, "after the element type");
        expect(TokenKind::LParen, "after the typed create operation");
        vector<ExprPtr> arguments = parse_argument_list();
        expect(TokenKind::RParen, "to close the create operation");
        return make_unique<CallExpr>(token.location,
                                     token.text + "." + operation.text,
                                     move(arguments), element_type);
      }
      // Generic struct instantiation or ADT variant access/construction:
      // `Box<int> { value: 42 }`, `Option<int>.Some(42)`, `Option<int>.None`,
      // `mod.Option<Box<int>>.None`. Disambiguated purely before consuming `<`.
      {
        size_t dot_look = 0;
        while (peek(dot_look).kind == TokenKind::Dot &&
               peek(dot_look + 1).kind == TokenKind::Identifier) {
          dot_look += 2;
        }
        size_t after_greater = 0;
        if (peek(dot_look).kind == TokenKind::Less &&
            lookahead_generic_expr_args(dot_look, after_greater)) {
          string generic_base = token.text;
          for (size_t i = 0; i < dot_look; i += 2) {
            advance();  // '.'
            generic_base += "." + advance().text;
          }
          vector<Type> type_args;
          vector<ExprPtr> value_args;
          vector<bool> argument_order;
          parse_generic_call_arguments(type_args, value_args, argument_order);
          if (allow_struct_init_ && check(TokenKind::LBrace)) {
            if (!value_args.empty()) {
              error_at(token, diag::kTypeMismatch,
                       "generic value arguments are only supported in function calls");
            }
            ExprPtr init = parse_struct_init(generic_base, token.location);
            static_cast<StructInitExpr&>(*init).set_type_arguments(move(type_args));
            return init;
          }
          // A generic function call: the angle brackets name the types and
          // compile-time values this call is written for, which is what the
          // checker monomorphizes with.
          if (check(TokenKind::LParen)) {
            advance();  // '('
            vector<ExprPtr> arguments = parse_argument_list();
            expect(TokenKind::RParen, "to close the generic call");
            auto call =
                make_unique<CallExpr>(token.location, generic_base, move(arguments));
            call->set_type_arguments(move(type_args));
            call->set_value_arguments(move(value_args));
            call->set_generic_argument_order(move(argument_order));
            return call;
          }
          if ((match(TokenKind::Dot) || match(TokenKind::ColonColon)) &&
              check(TokenKind::Identifier)) {
            if (!value_args.empty()) {
              error_at(token, diag::kTypeMismatch,
                       "generic value arguments are not supported on methods yet");
            }
            const Token member = advance();
            size_t method_after_greater = 0;
            const bool method_has_type_args =
                check(TokenKind::Less) &&
                lookahead_generic_expr_args(0, method_after_greater) &&
                peek(method_after_greater).kind == TokenKind::LParen;
            vector<Type> method_type_args;
            if (method_has_type_args)
              method_type_args = parse_generic_type_arguments();
            if (match(TokenKind::LParen)) {
              vector<ExprPtr> arguments = parse_argument_list();
              expect(TokenKind::RParen, "to close the call");
              auto call = make_unique<CallExpr>(
                  token.location, generic_base + "." + member.text,
                  move(arguments));
              call->set_type_arguments(move(type_args));
              if (method_has_type_args)
                call->set_method_type_arguments(move(method_type_args));
              return call;
            }
            auto mem = make_unique<MemberAccessExpr>(
                token.location, make_unique<NameExpr>(token.location, generic_base),
                member.text);
            mem->set_type_arguments(move(type_args));
            return mem;
          }
        }
      }
      // A dotted callable such as memory.profiler.capture() is distinguished
      // from member access by the final parenthesis. Preserve the complete
      // qualified name for semantic analysis and lowering.
      size_t qualified_parts = 0;
      size_t lookahead = 0;
      while (peek(lookahead).kind == TokenKind::Dot &&
             (peek(lookahead + 1).kind == TokenKind::Identifier ||
              (peek(lookahead + 1).kind == TokenKind::KwVar &&
               peek(lookahead + 2).kind == TokenKind::LParen))) {
        ++qualified_parts;
        lookahead += 2;
      }
      // A generic method named on a dotted receiver or class:
      // `records.map<int>(...)`, `Box.make<double>(...)`, or a module path.
      if (qualified_parts != 0 && peek(lookahead).kind == TokenKind::Less) {
        size_t after_greater = 0;
        if (lookahead_generic_expr_args(lookahead, after_greater) &&
            peek(after_greater).kind == TokenKind::LParen) {
          string qualified_name = token.text;
          for (size_t part = 0; part < qualified_parts; ++part) {
            advance();  // '.'
            qualified_name += "." + advance().text;
          }
          vector<Type> method_type_args = parse_generic_type_arguments();
          expect(TokenKind::LParen, "to open the generic method call");
          vector<ExprPtr> arguments = parse_argument_list();
          expect(TokenKind::RParen, "to close the generic method call");
          auto call = make_unique<CallExpr>(token.location, move(qualified_name),
                                            move(arguments));
          call->set_method_type_arguments(move(method_type_args));
          return call;
        }
      }
      if (qualified_parts != 0 && peek(lookahead).kind == TokenKind::LParen) {
        string qualified_name = token.text;
        for (size_t part = 0; part < qualified_parts; ++part) {
          advance();  // '.'
          qualified_name += "." + advance().text;
        }
        advance();  // '('
        vector<ExprPtr> arguments = parse_argument_list();
        expect(TokenKind::RParen, "to close the qualified call");
        return make_unique<CallExpr>(token.location, move(qualified_name),
                                     move(arguments));
      }
      // `module.Class::method(...)` or `Class::method(...)`: static method call
      // using the `::` namespace separator. A generic method may write its own
      // type arguments before the call: `Class::make<int>(...)`.
      if (peek(lookahead).kind == TokenKind::ColonColon &&
          peek(lookahead + 1).kind == TokenKind::Identifier) {
        size_t after_member = lookahead + 2;
        size_t after_greater = 0;
        const bool plain_call = peek(after_member).kind == TokenKind::LParen;
        const bool method_has_type_args =
            peek(after_member).kind == TokenKind::Less &&
            lookahead_generic_expr_args(after_member, after_greater) &&
            peek(after_greater).kind == TokenKind::LParen;
        if (plain_call || method_has_type_args) {
          string qualified_name = token.text;
          for (size_t part = 0; part < qualified_parts; ++part) {
            advance();  // '.'
            qualified_name += "." + advance().text;
          }
          advance();  // '::'
          const Token member = advance();
          vector<Type> method_type_args;
          if (method_has_type_args)
            method_type_args = parse_generic_type_arguments();
          advance();  // '('
          vector<ExprPtr> arguments = parse_argument_list();
          expect(TokenKind::RParen, "to close the qualified call");
          auto call = make_unique<CallExpr>(token.location,
                                            qualified_name + "." + member.text,
                                            move(arguments));
          if (method_has_type_args)
            call->set_method_type_arguments(move(method_type_args));
          return call;
        }
      }
      // `module.Struct { ... }`: qualified struct or class literal.
      if (allow_struct_init_ && qualified_parts != 0 &&
          peek(lookahead).kind == TokenKind::LBrace) {
        string qualified_name = token.text;
        for (size_t part = 0; part < qualified_parts; ++part) {
          advance();  // '.'
          qualified_name += "." + advance().text;
        }
        return parse_struct_init(move(qualified_name), token.location);
      }
      if ((token.text == "nullptr" || token.text == "NULL")) {
        // §8.7: `nullptr` is the null pointer literal. It is intentionally untyped
        // here; semantic analysis gives it the pointer type of its destination.
        return make_unique<IntegerLiteralExpr>(token.location, 0, "", true);
      }
      // `module.name` is a member access, except when it is immediately called:
      // then it is a call to a function in another module (Phase 5).
      if (check(TokenKind::Dot) &&
          (peek(1).kind == TokenKind::Identifier || peek(1).kind == TokenKind::KwVar) &&
          peek(2).kind == TokenKind::LParen) {
        advance();  // '.'
        const Token member = advance();
        advance();  // '('
        vector<ExprPtr> arguments = parse_argument_list();
        expect(TokenKind::RParen, "to close the call");
        return make_unique<CallExpr>(token.location, token.text + "." + member.text,
                                     move(arguments));
      }
      if (allow_struct_init_ && check(TokenKind::LBrace)) {
        return parse_struct_init(token.text, token.location);
      }
      if (match(TokenKind::LParen)) {
        vector<ExprPtr> arguments = parse_argument_list();
        expect(TokenKind::RParen, "to close the call");
        return make_unique<CallExpr>(token.location, token.text, move(arguments));
      }
      return make_unique<NameExpr>(token.location, token.text);
    }
    case TokenKind::LParen: {
      advance();
      const bool prev = allow_struct_init_;
      allow_struct_init_ = true;
      if (check(TokenKind::RParen)) {
        advance();
        allow_struct_init_ = prev;
        return make_unique<TupleLiteralExpr>(token.location, vector<ExprPtr>{});
      }
      ExprPtr first = parse_expression();
      if (match(TokenKind::Comma)) {
        vector<ExprPtr> tuple_elements;
        tuple_elements.push_back(move(first));
        if (!check(TokenKind::RParen)) {
          do {
            if (check(TokenKind::RParen)) break;
            tuple_elements.push_back(parse_expression());
          } while (match(TokenKind::Comma));
        }
        expect(TokenKind::RParen, "to close tuple expression");
        allow_struct_init_ = prev;
        return make_unique<TupleLiteralExpr>(token.location, move(tuple_elements));
      }
      expect(TokenKind::RParen, "to close the parenthesized expression");
      allow_struct_init_ = prev;
      return first;
    }
    case TokenKind::EndOfFile:
      error_at(token, diag::kUnexpectedToken, "unexpected end of file in an expression");
      break;
    default:
      if (is_reserved_future_keyword(token.kind)) {
        report_phase_gap(token, token_kind_name(token.kind), phase_for_keyword(token.kind));
      } else {
        error_at(token, diag::kUnexpectedToken,
                 "expected an expression, found " + describe_token(token));
      }
      advance();
      break;
  }
  auto placeholder = make_unique<IntegerLiteralExpr>(token.location, 0);
  placeholder->set_type(Type::error());
  return placeholder;
}

string_view unary_op_spelling(UnaryOp op) {
  switch (op) {
    case UnaryOp::Negate: return "-";
    case UnaryOp::Plus: return "+";
    case UnaryOp::LogicalNot: return "!";
    case UnaryOp::BitwiseNot: return "~";
    case UnaryOp::AddressOf: return "&";
    case UnaryOp::Dereference: return "*";
    case UnaryOp::PreIncrement: return "++";
    case UnaryOp::PreDecrement: return "--";
    case UnaryOp::PostIncrement: return "++";
    case UnaryOp::PostDecrement: return "--";
  }
  return "?";
}

string_view binary_op_spelling(BinaryOp op) {
  switch (op) {
    case BinaryOp::Add: return "+";
    case BinaryOp::Subtract: return "-";
    case BinaryOp::Multiply: return "*";
    case BinaryOp::Divide: return "/";
    case BinaryOp::Remainder: return "%";
    case BinaryOp::Exponentiate: return "**";
    case BinaryOp::BitwiseAnd: return "&";
    case BinaryOp::BitwiseOr: return "|";
    case BinaryOp::BitwiseXor: return "^";
    case BinaryOp::ShiftLeft: return "<<";
    case BinaryOp::ShiftRight: return ">>";
    case BinaryOp::Equal: return "==";
    case BinaryOp::NotEqual: return "!=";
    case BinaryOp::Less: return "<";
    case BinaryOp::LessEqual: return "<=";
    case BinaryOp::Greater: return ">";
    case BinaryOp::GreaterEqual: return ">=";
    case BinaryOp::LogicalAnd: return "&&";
    case BinaryOp::LogicalOr: return "||";
  }
  return "?";
}

const char* verify_mode_spelling(VerifyMode mode) {
  switch (mode) {
    case VerifyMode::Static: return "static";
    case VerifyMode::Runtime: return "runtime";
    case VerifyMode::Hybrid: return "hybrid";
  }
  return "static";
}

string_view binding_kind_spelling(BindingKind kind) {
  switch (kind) {
    case BindingKind::Let: return "let";
    case BindingKind::Var: return "var";
    case BindingKind::Const: return "const";
  }
  return "let";
}

}  // namespace nirq
