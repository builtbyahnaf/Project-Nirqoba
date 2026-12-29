// Recursive-descent parser for Nirqoba Phase 1, 2, 3 & 4 grammar.
#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Frontend/Ast.h"
#include "nirqoba/Frontend/Token.h"
#include "nirqoba/Platform/TargetPlatform.h"

namespace nirq {

class Parser {
 public:
  Parser(std::vector<Token> tokens, DiagnosticEngine& diagnostics,
         TargetPlatform platform = default_target_platform(),
         std::string source_text = {});

  std::unique_ptr<Program> parse_program();

 private:
  // The plain aliases this module has declared so far, keyed by their source
  // name. Generic aliases wait for Sema because they cannot be expanded until
  // their type arguments are known.
  std::unordered_map<std::string, Type> type_aliases_;
  std::unordered_set<std::string> declared_type_aliases_;
  // Target the module is parsed for. `@cfg(...)` predicates read this, and a
  // failed predicate excludes the guarded import or declaration before Sema.
  TargetPlatform target_platform_;

  // Token helpers.
  const Token& peek(std::size_t lookahead = 0) const;
  const Token& previous() const;
  bool check(TokenKind kind) const;
  bool match(TokenKind kind);
  Token advance();
  const Token& expect(TokenKind kind, std::string_view context);
  // Maintains the delimiter nesting used to tell a conditional's `:` from one
  // that closes an enclosing conditional or a `case` label.
  void account_consumed_token(TokenKind kind);

  // State a speculative parse can advance before it is abandoned and retried.
  // Diagnostics and `>>` token splits produced during the attempt are buffered
  // so a discarded attempt leaves no trace.
  struct SpeculativeCheckpoint {
    std::size_t position = 0;
    std::size_t delimiter_depth = 0;
    bool parse_depth_reported = false;
    std::size_t pending_diagnostic_count = 0;
    std::size_t pending_token_split_count = 0;
  };
  struct PendingTokenSplit {
    std::size_t index = 0;
    Token token;
  };
  SpeculativeCheckpoint begin_speculative_parse();
  void commit_speculative_parse();
  void restore_speculative_parse(const SpeculativeCheckpoint& checkpoint);
  // Parses a match/switch arm label: tries the pattern grammar first, then
  // re-reads the same tokens as an expression label when the pattern is not
  // followed by `if` or `arm_delimiter`. `reserve_colon` reserves a switch
  // arm's `:` while the fallback expression is parsed.
  PatternPtr parse_pattern_or_expression_label(TokenKind arm_delimiter,
                                                bool reserve_colon);

  // Diagnostics.
  void error_at(const Token& token, std::string_view code, std::string message);
  void report_phase_gap(const Token& token, std::string_view feature, std::string_view phase);
  void synchronize();

  // Declarations.
  std::unique_ptr<ModuleDecl> parse_module();
  std::unique_ptr<ImportDecl> parse_import();
  // Conditional compilation: `@cfg(predicate)` is parsed and evaluated against
  // `target_platform_` before the guarded import, declaration or member is
  // kept. `rendered` receives the annotation's canonical source spelling for
  // diagnostics that explain an inactive or conflicting declaration.
  bool parse_cfg_annotation(std::string* rendered = nullptr);
  bool parse_cfg_predicate();
  bool evaluate_cfg_atom(const Token& name_tok, const Token& arg_tok);
  bool evaluate_cfg_pointer_bits(const Token& name_tok, const Token& arg_tok);
  // One member's leading annotations. `public`/`private` and `@cfg(...)` may
  // appear in any order; multiple `@cfg` annotations combine with AND, exactly
  // as they do on top-level declarations.
  struct MemberAnnotations {
    Visibility visibility = Visibility::Private;
    bool cfg_active = true;
    bool cfg_guarded = false;
    bool is_static = false;
    std::string predicates;
    std::vector<std::string> requires_capabilities;
    bool has_requires_annotation = false;
    SourceLocation requires_location;
    std::vector<ResourceBudgetAnnotation> resource_budgets;
    DeadlineAnnotation deadline_annotation;
    bool has_deadline_annotation = false;
    std::vector<LockOrderAnnotation> lock_orders;
    bool has_resource_annotation() const {
      return !resource_budgets.empty() || has_deadline_annotation ||
             !lock_orders.empty();
    }
  };
  // Parses '@capability(...)' or '@requires(...)' starting at the '@'. The
  // arguments must be string literals; an empty list or non-string argument is
  // a diagnostic. Names are deduplicated into out_names.
  bool parse_capability_name_annotation(const char* annotation_name,
                                        std::vector<std::string>& out_names,
                                        SourceLocation& out_location);
  // NVE Phase 8.4 resource guarantee annotation parsers. Each expects peek()
  // to be the leading '@' token and consumes through the closing ')'.
  bool parse_budget_annotation(ResourceBudgetAnnotation& out_budget);
  bool parse_deadline_annotation(DeadlineAnnotation& out_deadline);
  bool parse_lock_order_annotation(LockOrderAnnotation& out_order);
  // NVE Phase 11 advanced-guarantee annotations. Each expects peek() to be
  // the leading '@' token and consumes the complete annotation.
  bool parse_flag_annotation(const char* annotation_name,
                             SourceLocation& out_location);
  bool parse_liveness_annotation(LivenessAnnotation& out_liveness);
  bool parse_non_negative_uint64_literal(const char* context,
                                         std::uint64_t& out_value);
  // Parses member annotations up to the first token that starts the member
  // itself. `allow_static` accepts `static` before a class method, and
  // `allow_visibility` accepts `public`/`private`. Returns false only when a
  // member-level annotation was malformed (a diagnostic is already reported);
  // the member is still parsed and then excluded.
  bool parse_member_annotations(MemberAnnotations& annotations,
                                bool allow_visibility, bool allow_static,
                                const char* owner);
  // Records a declaration dropped by `@cfg(...)` so Sema can report a missing
  // implementation precisely for the current target.
  void record_excluded_declaration(Program& program, const char* kind,
                                   const std::string& name,
                                   const SourceLocation& location,
                                   const std::string& predicate);
  // Conflicting conditional implementations: when two active declarations of
  // one type or non-generic function name are selected and at least one was
  // `@cfg`-guarded, reports NRQ2018 with both arms instead of a generic
  // duplicate-name error. Returns true when the conflict was reported and the
  // later declaration must be dropped.
  bool report_cfg_conflict(Program& program, const char* kind,
                           const std::string& name,
                           const SourceLocation& location, bool cfg_guarded,
                           const std::string& predicate,
                           const std::string& display_name = {});
  struct CfgDeclarationRecord {
    std::string kind;
    std::string display_name;
    SourceLocation location;
    std::string predicate;
    bool cfg_guarded = false;
  };
  bool report_cfg_conflict_in(
      std::unordered_map<std::string, CfgDeclarationRecord>& table,
      const char* kind, const std::string& name,
      const SourceLocation& location, bool cfg_guarded,
      const std::string& predicate, const std::string& display_name = {});
  std::unordered_map<std::string, CfgDeclarationRecord> active_cfg_types_;
  std::unordered_map<std::string, CfgDeclarationRecord> active_cfg_functions_;
  std::unordered_map<std::string, CfgDeclarationRecord> active_cfg_consts_;
  std::vector<std::string> parse_type_parameter_list();
  // Function generic parameter lists may mix type parameters with compile-time
  // integer parameters written `const N: int`.
  bool parse_function_generic_parameters(
      std::vector<std::string>& type_parameters,
      std::vector<GenericValueParameter>& value_parameters,
      std::vector<bool>& generic_parameter_order);
  // The `where T: Trait, U: Trait` tail of a generic declaration. Returns an empty
  // list when no `where` follows, so a non-generic signature is unchanged.
  std::vector<TypeBound> parse_where_clause();
  bool lookahead_generic_expr_args(std::size_t start_offset,
                                   std::size_t& after_greater_offset) const;
  std::vector<Type> parse_generic_type_arguments();
  // A call site's angle-bracket arguments, which may mix types and compile-time
  // values. `generic_argument_order` records true for each value argument.
  void parse_generic_call_arguments(std::vector<Type>& type_arguments,
                                    std::vector<ExprPtr>& value_arguments,
                                    std::vector<bool>& generic_argument_order);
  bool generic_argument_starts_value(std::size_t offset) const;
  std::unique_ptr<StructDecl> parse_struct(Visibility visibility = Visibility::Public,
                                           bool repr_c = false,
                                           Program* program = nullptr);
  // `type Name = Target;` names a type the module already has. The alias is
  // resolved here, so every annotation that follows sees the target itself.
  // `active` is false when `@cfg(...)` excluded the alias; it is parsed in
  // full but registers no alias for later declarations.
  void parse_type_alias(Visibility visibility, Program& program,
                        bool active = true, bool cfg_guarded = false,
                        const std::string& predicate = {});
  std::unique_ptr<ConstDecl> parse_const(Visibility visibility = Visibility::Public,
                                         bool active = true);
  // `external`: the declaration names a C symbol, so it ends at `;` instead of
  // opening a body.
  // `member`: a class method, written `function name(...) -> Type`; its return
  // type follows the parameter list instead of preceding the keyword.
  std::unique_ptr<FunctionDecl> parse_function(Visibility visibility = Visibility::Public,
                                               bool external = false,
                                               bool prototype = false,
                                               bool member = false,
                                               bool comptime = false,
                                               bool allow_body = false);
  Type parse_type_annotation();

  // Statements.
  std::unique_ptr<BlockStmt> parse_block();
  StmtPtr parse_statement();
  StmtPtr parse_variable_declaration(bool nullable = false);
  // C-style declarations: `Point p = {1, 2};`, `ptr int g = NULL;`, and the
  // `var <type> <name> = value;` alternative.
  StmtPtr parse_type_first_declaration(bool nullable, BindingKind binding);
  // Contextual `seal`: declaration `seal T name = value;` / `seal name = value;`
  // or transition `seal name;`.
  StmtPtr parse_seal_statement();
  bool starts_type_first_declaration() const;
  bool starts_type_first_declaration_at(std::size_t offset) const;
  // Token-level mirror of parse_type_annotation, used only to decide whether a
  // statement begins with a type. Answers the offset just past the type's tokens.
  std::size_t skip_type_tokens(std::size_t offset) const;
  // Phase 10 structural primitives. Each builds its node and leaves typing and
  // lowering to Sema, which reports the gap in the meantime.
  std::unique_ptr<EnumDecl> parse_enum(Visibility visibility, Program& program);
  std::unique_ptr<ClassDecl> parse_class(Visibility visibility, Program& program);
  std::unique_ptr<TraitDecl> parse_trait(Visibility visibility, Program& program);
  std::unique_ptr<InterfaceDecl> parse_interface(Visibility visibility, Program& program);
  std::unique_ptr<ImplDecl> parse_impl(Visibility visibility, Program& program);
  // The member list a trait or interface body holds: method signatures only.
  std::vector<std::unique_ptr<FunctionDecl>> parse_prototype_members(
      const char* owner, Program& program, const std::string& qualified_owner);
  StmtPtr parse_stream_for();
  StmtPtr parse_with_timeout();
  StmtPtr parse_do_while();
  StmtPtr parse_goto();
  StmtPtr parse_label();
  StmtPtr parse_destructuring();
  // Recursive patterns shared by `switch`, `match`, `is`, and destructuring.
  PatternPtr parse_pattern();
  PatternPtr parse_pattern_or();
  PatternPtr parse_pattern_atom();
  PatternPtr parse_pattern_literal();
  PatternPtr parse_pattern_range_endpoint();
  StmtPtr parse_assignment_or_expression();
  StmtPtr parse_if();
  // Strict static verification scope: `verify { require cond; assert cond; }`.
  StmtPtr parse_verify();
  StmtPtr parse_reject();
  StmtPtr parse_while();
  StmtPtr parse_for();
  StmtPtr parse_switch();
  // `match subject { pattern [if condition] => value, ... }`: dispatch as an
  // expression, so an arm's value is the value of the whole construct.
  ExprPtr parse_match();
  StmtPtr parse_match_statement();
  bool parse_match_arm(MatchArm& arm);
  // `case <literal>:` or `default:`; the arm's statements live in braces.
  bool parse_switch_arm(SwitchCase& arm, bool& seen_default);
  StmtPtr parse_break();
  StmtPtr parse_continue();

  // Expressions — full Pratt hierarchy.
  ExprPtr parse_expression();
  ExprPtr parse_conditional();
  // A `?` either propagates a Result (postfix) or introduces the true branch of
  // a conditional. The next tokens decide: a branch has a `:` at the same depth
  // before the expression can end, a propagation does not.
  bool question_opens_branch() const;
  ExprPtr parse_logical_or();
  ExprPtr parse_logical_and();
  ExprPtr parse_bitwise_or();
  ExprPtr parse_bitwise_xor();
  ExprPtr parse_bitwise_and();
  ExprPtr parse_equality();
  ExprPtr parse_relational();
  ExprPtr parse_shift();
  ExprPtr parse_additive();
  ExprPtr parse_multiplicative();
  ExprPtr parse_cast();
  ExprPtr parse_exponentiation();
  ExprPtr parse_unary();
  ExprPtr parse_postfix();
  ExprPtr parse_primary();
  // `fn (a: int, b: int) -> int { ... }` or `|a: int| -> int { ... }`: an
  // anonymous function as an expression.
  ExprPtr parse_closure();
  ExprPtr parse_pipe_closure();
  // `attempt <expr> fetch_error { error_type A: ... }`
  ExprPtr parse_attempt(const Token& attempt_token);
  // `fallback <expr>;`, legal only inside a `fetch_error` arm.
  StmtPtr parse_fallback();
  // `resolve <expr>;`, legal only inside a grouped attempt body or its arms.
  StmtPtr parse_resolve();
  // The `{ error_type ... }` arm list both attempt forms share.
  std::vector<AttemptArm> parse_fetch_error_arms();
  ExprPtr parse_array_literal();
  ExprPtr parse_struct_init(std::string struct_name, SourceLocation location);
  std::vector<ExprPtr> parse_argument_list();

  // Recursive descent is bounded so pathologically nested source reports a
  // diagnostic instead of exhausting the stack.
  static constexpr std::size_t kMaxParseDepth = 256;
  class DepthGuard {
   public:
    explicit DepthGuard(Parser& parser) : parser_(parser) { ++parser_.parse_depth_; }
    ~DepthGuard() { --parser_.parse_depth_; }
    DepthGuard(const DepthGuard&) = delete;
    DepthGuard& operator=(const DepthGuard&) = delete;

   private:
    Parser& parser_;
  };
  bool at_parse_depth_limit() const { return parse_depth_ >= kMaxParseDepth; }
  void report_parse_depth_limit();

  std::vector<Token> tokens_;
  // Original source text of the module, used to slice the exact expression a
  // `verify` clause was written with. Empty when the parser is driven directly
  // from tokens by a unit test; the slice then falls back to token spelling.
  std::string source_text_;
  std::size_t position_ = 0;
  // The delimiter nesting at each conditional true branch or `case` label whose
  // terminating `:` has not been read yet. A `?` may only claim a colon once
  // these enclosing constructs have theirs.
  std::size_t delimiter_depth_ = 0;
  std::vector<std::size_t> open_expression_colons_;
  std::size_t speculative_depth_ = 0;
  std::vector<Diagnostic> pending_diagnostics_;
  std::vector<PendingTokenSplit> pending_token_splits_;
  // Set while a cast's target type is parsed: a trailing `*` is then a
  // multiplication operator when an operand follows it.
  bool cast_type_star_is_operator_ = false;
  // The first '>' produced by splitting a lexer `>>` token. The vector slot
  // holds the second '>' so no insertion (and no reallocation) is needed.
  Token split_greater_;
  std::size_t parse_depth_ = 0;
  bool parse_depth_reported_ = false;
  DiagnosticEngine& diagnostics_;
  bool allow_struct_init_ = true;
  // Verification-expression modes. `old(...)` is recognized only while parsing
  // an `ensure` or `invariant` condition; `result` is recognized only inside an
  // `ensure` condition. Outside those clauses they remain ordinary identifiers.
  bool allow_old_expression_ = false;
  bool allow_result_expression_ = false;
  // Names visible while parsing a generic function body whose value can be
  // written as a compile-time generic argument (`helper<T, N>`). Top-level
  // constants are also remembered so `f<int, SIZE>` can distinguish the value
  // spelling from a type argument.
  std::vector<std::string> active_value_parameters_;
  std::unordered_set<std::string> declared_constants_;
};

std::string_view phase_for_keyword(TokenKind kind);

}  // namespace nirq
