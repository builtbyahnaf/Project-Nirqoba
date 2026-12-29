#include "nirqoba/Frontend/AstPrinter.h"

#include <sstream>

namespace nirq {
namespace {

class Printer {
 public:
  std::string print(const Program& program) {
    out_ << "program\n";
    if (program.module_decl()) {
      out_ << "  module @" << program.module_decl()->name() << "\n";
    }
    for (const auto& imp : program.imports()) {
      if (imp->is_selective()) {
        out_ << "  import @" << imp->module_name() << "." << imp->item_name();
      } else {
        out_ << "  import @" << imp->dotted_path();
      }
      if (imp->is_aliased()) out_ << " as " << imp->alias();
      out_ << "\n";
    }
    for (const auto& str : program.structs()) {
      print_struct(*str);
    }
    for (const auto& decl : program.enums()) {
      print_enum(*decl);
    }
    for (const auto& decl : program.consts()) {
      out_ << "  " << visibility_spelling(decl->visibility()) << " const "
           << decl->type().to_string() << " @" << decl->name() << " = "
           << expression(decl->value()) << "\n";
    }
    for (const StaticAssertDecl& assert_decl : program.static_asserts()) {
      out_ << "  static_assert(";
      if (assert_decl.condition) out_ << expression(*assert_decl.condition);
      if (assert_decl.has_message) out_ << ", \"" << assert_decl.message << "\"";
      out_ << ")\n";
    }
    for (const auto& decl : program.classes()) {
      print_class(*decl);
    }
    for (const auto& decl : program.traits()) {
      print_abstract("trait", decl->name(), decl->methods(), decl->location(),
                     decl->visibility());
    }
    for (const auto& decl : program.interfaces()) {
      print_abstract("interface", decl->name(), decl->methods(), decl->location(),
                     decl->visibility());
    }
    for (const auto& function : program.functions()) {
      print_function(*function);
    }
    return out_.str();
  }

 private:
  void indent() {
    for (int level = 0; level < depth_; ++level) out_ << "  ";
  }

  void print_enum(const EnumDecl& decl) {
    indent();
    out_ << visibility_spelling(decl.visibility()) << " enum @" << decl.name();
    if (!decl.type_parameters().empty()) {
      out_ << "<";
      for (std::size_t i = 0; i < decl.type_parameters().size(); ++i) {
        if (i > 0) out_ << ", ";
        out_ << decl.type_parameters()[i];
      }
      out_ << ">";
    }
    out_ << " (" << decl.location().line << ":" << decl.location().column << ")\n";
    ++depth_;
    for (const Enumerator& value : decl.enumerators()) {
      indent();
      out_ << value.name;
      if (value.has_payload) {
        out_ << "(";
        for (std::size_t i = 0; i < value.payload_types.size(); ++i) {
          if (i > 0) out_ << ", ";
          out_ << value.payload_types[i].to_string();
        }
        out_ << ")";
      } else if (value.value) {
        out_ << " = " << expression(*value.value);
      }
      out_ << "\n";
    }
    --depth_;
  }

  void print_class(const ClassDecl& decl) {
    indent();
    out_ << visibility_spelling(decl.visibility()) << " class @" << decl.name() << " ("
         << decl.location().line << ":" << decl.location().column << ")\n";
    ++depth_;
    for (const Parameter& field : decl.fields()) {
      indent();
      out_ << field.type.to_string() << " @" << field.name << "\n";
    }
    for (const auto& method : decl.methods()) {
      out_ << "  ";
      print_function(*method);
    }
    --depth_;
  }

  // A trait or interface body holds signatures only, so the dump names each one
  // where a class would print a full function.
  void print_abstract(const char* keyword, const std::string& name,
                      const std::vector<std::unique_ptr<FunctionDecl>>& methods,
                      const SourceLocation& location, Visibility visibility) {
    indent();
    out_ << visibility_spelling(visibility) << " " << keyword << " @" << name << " ("
         << location.line << ":" << location.column << ")\n";
    ++depth_;
    for (const auto& method : methods) {
      indent();
      out_ << "signature @" << method->name() << " : "
           << method->return_type().to_string() << "\n";
    }
    --depth_;
  }

  void print_struct(const StructDecl& str) {
    indent();
    out_ << visibility_spelling(str.visibility()) << " struct @" << str.name();
    if (!str.type_parameters().empty()) {
      out_ << "<";
      for (std::size_t i = 0; i < str.type_parameters().size(); ++i) {
        if (i > 0) out_ << ", ";
        out_ << str.type_parameters()[i];
      }
      out_ << ">";
    }
    out_ << " (" << str.location().line << ":" << str.location().column << ")\n";
    ++depth_;
    for (const auto& field : str.fields()) {
      indent();
      out_ << "field " << field.name << " : " << field.type.to_string() << "\n";
    }
    --depth_;
  }

  void print_function(const FunctionDecl& function) {
    indent();
    out_ << visibility_spelling(function.visibility());
    if (function.is_comptime()) out_ << " comptime";
    out_ << " function @" << function.name();
    // A generic declaration names its type variables and the bounds each one has
    // to satisfy; the body is only ever checked through an instance.
    if (function.is_generic()) {
      out_ << "<";
      for (size_t i = 0; i < function.type_parameters().size(); ++i) {
        if (i != 0) out_ << ", ";
        out_ << function.type_parameters()[i];
      }
      out_ << ">";
    }
    out_ << " : " << function.return_type().to_string();
    if (!function.return_type().is_valid()) out_ << " (error)";
    out_ << " (" << function.location().line << ":" << function.location().column << ")\n";
    ++depth_;
    for (const TypeBound& bound : function.bounds()) {
      indent();
      out_ << "bound " << bound.type_parameter << " : " << bound.trait_name << "\n";
    }
    if (function.parameters().empty()) {
      indent();
      out_ << "params: none\n";
    }
    for (const Parameter& parameter : function.parameters()) {
      indent();
      out_ << "param " << parameter.name << " : " << parameter.type.to_string() << "\n";
    }
    // An extern declaration stops at the parameter list: the body is the C
    // object's, not this translation unit's.
    if (function.has_body()) print_block(function.body());
    else {
      indent();
      out_ << "extern (no body)\n";
    }
    --depth_;
  }

  void print_block(const BlockStmt& block) {
    indent();
    out_ << "block\n";
    ++depth_;
    for (const StmtPtr& statement : block.statements()) {
      print_statement(*statement);
    }
    --depth_;
  }

  std::string pattern_spelling(const Pattern& pattern) {
    switch (pattern.kind) {
      case PatternKind::Wildcard:
        return "_";
      case PatternKind::Rest:
        return "..";
      case PatternKind::Binding: {
        std::string text;
        if (pattern.binding.has_explicit_type)
          text += pattern.binding.type.to_string() + " ";
        text += pattern.binding.name;
        if (pattern.subpattern)
          text += " @ " + pattern_spelling(*pattern.subpattern);
        return text;
      }
      case PatternKind::Literal:
        if (pattern.literal_expr) return expression(*pattern.literal_expr);
        switch (pattern.literal_kind) {
          case PatternLiteralKind::Integer:
            return std::to_string(pattern.int_value);
          case PatternLiteralKind::Float:
            return std::to_string(pattern.float_value);
          case PatternLiteralKind::Char:
            return "'" + std::to_string(pattern.int_value) + "'";
          case PatternLiteralKind::Bool:
            return pattern.bool_value ? "true" : "false";
          case PatternLiteralKind::String:
            return "\"" + pattern.string_value + "\"";
          case PatternLiteralKind::EnumVariant:
            return pattern.enum_type_name + "." + pattern.enum_variant_name;
          case PatternLiteralKind::AdtUnitVariant:
          default:
            return "<literal>";
        }
      case PatternKind::Range: {
        const auto endpoint = [&](const PatternPtr& bound) {
          if (!bound) return std::string("<bound>");
          if (bound->kind == PatternKind::Binding)
            return bound->binding.name;
          return pattern_spelling(*bound);
        };
        return endpoint(pattern.range_lower) +
               (pattern.range_inclusive ? "..=" : "..") +
               endpoint(pattern.range_upper);
      }
      case PatternKind::Variant: {
        std::string text;
        if (!pattern.pattern_enum_name.empty()) {
          text += pattern.pattern_enum_name;
          if (!pattern.pattern_type_args.empty()) {
            text += "<";
            for (std::size_t i = 0; i < pattern.pattern_type_args.size(); ++i) {
              if (i != 0) text += ", ";
              text += pattern.pattern_type_args[i].to_string();
            }
            text += ">";
          }
          text += ".";
        }
        text += pattern.pattern_variant_name;
        if (pattern.has_parens || !pattern.elements.empty()) {
          text += "(";
          for (std::size_t i = 0; i < pattern.elements.size(); ++i) {
            if (i != 0) text += ", ";
            if (pattern.elements[i])
              text += pattern_spelling(*pattern.elements[i]);
          }
          text += ")";
        }
        return text;
      }
      case PatternKind::Struct: {
        std::string text = pattern.struct_name;
        if (!pattern.pattern_type_args.empty()) {
          text += "<";
          for (std::size_t i = 0; i < pattern.pattern_type_args.size(); ++i) {
            if (i != 0) text += ", ";
            text += pattern.pattern_type_args[i].to_string();
          }
          text += ">";
        }
        text += " { ";
        bool first = true;
        for (const PatternField& field : pattern.fields) {
          if (!first) text += ", ";
          first = false;
          text += field.name;
          if (field.pattern) {
            const bool shorthand =
                field.pattern->kind == PatternKind::Binding &&
                field.pattern->binding.shorthand &&
                field.pattern->binding.name == field.name &&
                !field.pattern->binding.has_explicit_type;
            if (!shorthand)
              text += ": " + pattern_spelling(*field.pattern);
          }
        }
        if (pattern.has_rest) {
          if (!first) text += ", ";
          text += "..";
        }
        text += " }";
        return text;
      }
      case PatternKind::Tuple: {
        std::string text = "(";
        for (std::size_t i = 0; i < pattern.elements.size(); ++i) {
          if (i != 0) text += ", ";
          if (pattern.elements[i])
            text += pattern_spelling(*pattern.elements[i]);
        }
        return text + ")";
      }
      case PatternKind::Array: {
        std::string text = "[";
        for (std::size_t i = 0; i < pattern.elements.size(); ++i) {
          if (i != 0) text += ", ";
          if (pattern.elements[i])
            text += pattern_spelling(*pattern.elements[i]);
        }
        return text + "]";
      }
      case PatternKind::Or: {
        std::string text;
        for (std::size_t i = 0; i < pattern.elements.size(); ++i) {
          if (i != 0) text += " | ";
          if (pattern.elements[i])
            text += pattern_spelling(*pattern.elements[i]);
        }
        return text;
      }
    }
    return "<pattern>";
  }

  void print_statement(const Stmt& statement) {
    switch (statement.kind()) {
      case Stmt::Kind::Block:
        print_block(static_cast<const BlockStmt&>(statement));
        return;
      case Stmt::Kind::VariableDeclaration: {
        const auto& declaration = static_cast<const VariableDeclarationStmt&>(statement);
        indent();
        if (declaration.is_sealed()) {
          out_ << "seal ";
        } else {
          out_ << binding_kind_spelling(declaration.binding()) << " ";
        }
        out_ << declaration.name();
        if (declaration.has_annotation()) {
          out_ << " : " << declaration.annotation().to_string();
        }
        out_ << " = " << expression(declaration.initializer()) << "\n";
        return;
      }
      case Stmt::Kind::Seal: {
        const auto& seal = static_cast<const SealStmt&>(statement);
        indent();
        out_ << "seal " << seal.name() << "\n";
        return;
      }
      case Stmt::Kind::Destructuring: {
        const auto& destructure = static_cast<const DestructuringStmt&>(statement);
        indent();
        if (destructure.pattern_ptr() != nullptr) {
          out_ << binding_kind_spelling(destructure.binding()) << " "
               << pattern_spelling(*destructure.pattern_ptr()) << " = "
               << expression(destructure.value()) << "\n";
        } else {
          out_ << binding_kind_spelling(destructure.binding()) << " (";
          for (std::size_t i = 0; i < destructure.names().size(); ++i) {
            if (i > 0) out_ << ", ";
            out_ << destructure.names()[i];
          }
          out_ << ") = " << expression(destructure.value()) << "\n";
        }
        return;
      }
      case Stmt::Kind::Assignment: {
        const auto& assignment = static_cast<const AssignmentStmt&>(statement);
        indent();
        out_ << "assign " << (assignment.is_simple_name() ? assignment.name() : expression(assignment.target()))
             << " = " << expression(assignment.value()) << "\n";
        return;
      }
      case Stmt::Kind::CompoundAssignment: {
        const auto& compound = static_cast<const CompoundAssignmentStmt&>(statement);
        indent();
        out_ << "assign " << (compound.is_simple_name() ? compound.name() : expression(compound.target()))
             << " " << binary_op_spelling(compound.op()) << "= "
             << expression(compound.value()) << "\n";
        return;
      }
      case Stmt::Kind::If: {
        const auto& if_stmt = static_cast<const IfStmt&>(statement);
        indent();
        out_ << "if " << expression(if_stmt.condition()) << "\n";
        print_block(if_stmt.then_branch());
        if (if_stmt.has_else()) {
          indent();
          out_ << "else\n";
          print_statement(*if_stmt.else_branch());
        }
        return;
      }
      case Stmt::Kind::StreamFor: {
        const auto& loop = static_cast<const StreamForStmt&>(statement);
        indent();
        out_ << "await for " << loop.item_name() << " in " << loop.stream_name()
             << "\n";
        print_block(loop.body());
        return;
      }
      case Stmt::Kind::Timeout: {
        const auto& region = static_cast<const TimeoutStmt&>(statement);
        indent();
        out_ << "with_timeout(" << expression(region.duration()) << ")\n";
        print_block(region.body());
        return;
      }
      case Stmt::Kind::While: {
        const auto& while_stmt = static_cast<const WhileStmt&>(statement);
        indent();
        out_ << "while " << expression(while_stmt.condition()) << "\n";
        print_block(while_stmt.body());
        return;
      }
      case Stmt::Kind::For: {
        const auto& for_stmt = static_cast<const ForStmt&>(statement);
        indent();
        out_ << "for\n";
        print_block(for_stmt.body());
        return;
      }
      case Stmt::Kind::ForIn: {
        const auto& for_in = static_cast<const ForInStmt&>(statement);
        indent();
        out_ << "for " << for_in.item_name() << " in " << expression(for_in.container()) << "\n";
        print_block(for_in.body());
        return;
      }
      case Stmt::Kind::Switch: {
        const auto& switch_stmt = static_cast<const SwitchStmt&>(statement);
        indent();
        out_ << "switch (" << expression(switch_stmt.subject()) << ")\n";
        ++depth_;
        for (const SwitchCase& arm : switch_stmt.cases()) {
          indent();
          if (arm.pattern) {
            out_ << "case " << pattern_spelling(*arm.pattern);
            if (arm.guard) out_ << " if " << expression(*arm.guard);
            out_ << "\n";
          } else if (arm.is_adt_pattern) {
            out_ << "case " << arm.pattern_enum_name << "."
                 << arm.pattern_variant_name << "(";
            for (std::size_t i = 0; i < arm.pattern_bindings.size(); ++i) {
              if (i > 0) out_ << ", ";
              if (arm.pattern_bindings[i].has_explicit_type)
                out_ << arm.pattern_bindings[i].type.to_string() << " ";
              out_ << arm.pattern_bindings[i].name;
            }
            out_ << ")\n";
          } else if (arm.label) {
            out_ << "case " << expression(*arm.label) << "\n";
          } else {
            out_ << "default\n";
          }
          if (arm.body) print_block(*arm.body);
        }
        --depth_;
        return;
      }
      case Stmt::Kind::Match: {
        const auto& match_stmt = static_cast<const MatchStmt&>(statement);
        indent();
        out_ << "match " << expression(match_stmt.subject()) << "\n";
        ++depth_;
        for (const MatchStmtArm& arm : match_stmt.arms()) {
          indent();
          if (arm.pattern) out_ << "case " << pattern_spelling(*arm.pattern);
          if (arm.guard) out_ << " if " << expression(*arm.guard);
          out_ << "\n";
          if (arm.body) print_block(*arm.body);
        }
        --depth_;
        return;
      }
      case Stmt::Kind::DoWhile: {
        const auto& loop = static_cast<const DoWhileStmt&>(statement);
        indent();
        out_ << "do\n";
        print_block(loop.body());
        indent();
        out_ << "while (" << expression(loop.condition()) << ")\n";
        return;
      }
      case Stmt::Kind::Goto: {
        const auto& jump = static_cast<const GotoStmt&>(statement);
        indent();
        out_ << "goto " << jump.label() << "\n";
        return;
      }
      case Stmt::Kind::Label: {
        const auto& labeled = static_cast<const LabelStmt&>(statement);
        indent();
        out_ << labeled.name() << ":\n";
        if (labeled.body()) {
          ++depth_;
          print_statement(*labeled.body());
          --depth_;
        }
        return;
      }
      case Stmt::Kind::Break:
        indent();
        out_ << "break\n";
        return;
      case Stmt::Kind::Continue:
        indent();
        out_ << "continue\n";
        return;
      case Stmt::Kind::Return: {
        const auto& return_statement = static_cast<const ReturnStmt&>(statement);
        indent();
        out_ << "return";
        if (return_statement.has_value()) out_ << " " << expression(*return_statement.value());
        out_ << "\n";
        return;
      }
      case Stmt::Kind::DeferredCleanup: {
        const auto& deferred = static_cast<const DeferredCleanupStmt&>(statement);
        indent();
        out_ << "defer " << expression(deferred.expression()) << "\n";
        return;
      }
      case Stmt::Kind::Resolve: {
        const auto& resolve = static_cast<const ResolveStmt&>(statement);
        indent();
        out_ << "resolve " << expression(resolve.value()) << "\n";
        return;
      }
      case Stmt::Kind::Fallback: {
        const auto& fallback = static_cast<const FallbackStmt&>(statement);
        indent();
        out_ << "fallback " << expression(fallback.value()) << "\n";
        return;
      }
      case Stmt::Kind::TaskScope: {
        const auto& scope = static_cast<const TaskScopeStmt&>(statement);
        indent();
        out_ << "task_scope\n";
        print_block(scope.body());
        return;
      }
      case Stmt::Kind::Verify: {
        const auto& verify = static_cast<const VerifyStmt&>(statement);
        const bool standalone_reject = verify.is_standalone_reject();
        indent();
        out_ << (standalone_reject ? "reject" : "verify");
        if (verify.mode() != VerifyMode::Static)
          out_ << " " << verify_mode_spelling(verify.mode());
        out_ << "\n";
        ++depth_;
        for (const VerifyClause& clause : verify.clauses()) {
          indent();
          const char* keyword = "assert";
          if (standalone_reject) {
            keyword = "forbid";
          } else {
            switch (clause.kind) {
              case VerifyClauseKind::Require: keyword = "require"; break;
              case VerifyClauseKind::Assert: keyword = "assert"; break;
              case VerifyClauseKind::Ensure: keyword = "ensure"; break;
              case VerifyClauseKind::Invariant: keyword = "invariant"; break;
              case VerifyClauseKind::Reject: keyword = "reject"; break;
            }
          }
          out_ << keyword << " " << expression(*clause.condition) << "\n";
        }
        --depth_;
        return;
      }
      case Stmt::Kind::Expression: {
        const auto& expression_statement = static_cast<const ExprStmt&>(statement);
        indent();
        out_ << "expr " << expression(expression_statement.expr()) << "\n";
        return;
      }
    }
  }

  std::string expression(const Expr& expr) {
    switch (expr.kind()) {
      case Expr::Kind::IntegerLiteral:
        return std::to_string(static_cast<const IntegerLiteralExpr&>(expr).value());
      case Expr::Kind::FloatLiteral:
        return std::to_string(static_cast<const FloatLiteralExpr&>(expr).value());
      case Expr::Kind::CharLiteral:
        return "'" + std::to_string(static_cast<const CharLiteralExpr&>(expr).value()) + "'";
      case Expr::Kind::StringLiteral: {
        const std::string& value = static_cast<const StringLiteralExpr&>(expr).value();
        std::string escaped;
        for (const char c : value) {
          switch (c) {
            case '\n': escaped += "\\n"; break;
            case '\t': escaped += "\\t"; break;
            case '\r': escaped += "\\r"; break;
            case '"': escaped += "\\\""; break;
            case '\\': escaped += "\\\\"; break;
            default: escaped.push_back(c); break;
          }
        }
        return "\"" + escaped + "\"";
      }
      case Expr::Kind::BoolLiteral:
        return static_cast<const BoolLiteralExpr&>(expr).value() ? "true" : "false";
      case Expr::Kind::ArrayLiteral: {
        const auto& arr = static_cast<const ArrayLiteralExpr&>(expr);
        std::string text = "[";
        for (std::size_t i = 0; i < arr.elements().size(); ++i) {
          if (i > 0) text += ", ";
          text += expression(*arr.elements()[i]);
        }
        return text + "]";
      }
      case Expr::Kind::TupleLiteral: {
        const auto& tup = static_cast<const TupleLiteralExpr&>(expr);
        std::string text = "(";
        for (std::size_t i = 0; i < tup.elements().size(); ++i) {
          if (i > 0) text += ", ";
          text += expression(*tup.elements()[i]);
        }
        return text + ")";
      }
      case Expr::Kind::Index: {
        const auto& idx = static_cast<const IndexExpr&>(expr);
        return expression(idx.base()) + "[" + expression(idx.index()) + "]";
      }
      case Expr::Kind::MemberAccess: {
        const auto& mem = static_cast<const MemberAccessExpr&>(expr);
        if (mem.is_tuple_access()) {
          return expression(mem.base()) + "." + std::to_string(mem.tuple_index());
        }
        return expression(mem.base()) + "." + mem.member();
      }
      case Expr::Kind::StructInit: {
        const auto& init = static_cast<const StructInitExpr&>(expr);
        std::string text = init.struct_name() + " {";
        if (init.is_positional()) {
          for (std::size_t i = 0; i < init.positional_inits().size(); ++i) {
            if (i > 0) text += ", ";
            text += expression(*init.positional_inits()[i]);
          }
        } else {
          for (std::size_t i = 0; i < init.field_inits().size(); ++i) {
            if (i > 0) text += ", ";
            text += init.field_inits()[i].first + ": " + expression(*init.field_inits()[i].second);
          }
        }
        return text + "}";
      }
      case Expr::Kind::Name:
        return static_cast<const NameExpr&>(expr).name();
      case Expr::Kind::Readonly:
        return "readonly " + expression(
            static_cast<const ReadonlyExpr&>(expr).operand());
      case Expr::Kind::Old:
        return "old(" + expression(static_cast<const OldExpr&>(expr).operand()) +
               ")";
      case Expr::Kind::Result:
        return "result";
      case Expr::Kind::Call: {
        const auto& call = static_cast<const CallExpr&>(expr);
        std::string text = call.callee_expr()
                               ? expression(*call.callee_expr()) + "("
                               : call.callee() + "(";
        for (std::size_t index = 0; index < call.arguments().size(); ++index) {
          if (index != 0) text += ", ";
          text += expression(*call.arguments()[index]);
        }
        return text + ")";
      }
      case Expr::Kind::Unary: {
        const auto& unary = static_cast<const UnaryExpr&>(expr);
        return "(" + std::string(unary_op_spelling(unary.op())) + expression(unary.operand()) + ")";
      }
      case Expr::Kind::Binary: {
        const auto& binary = static_cast<const BinaryExpr&>(expr);
        return "(" + expression(binary.lhs()) + " " + std::string(binary_op_spelling(binary.op())) +
               " " + expression(binary.rhs()) + ")";
      }
      case Expr::Kind::Await: {
        const auto& awaited = static_cast<const AwaitExpr&>(expr);
        return "await " + expression(awaited.operand());
      }
      case Expr::Kind::Propagate: {
        const auto& propagated = static_cast<const PropagateExpr&>(expr);
        return "propagate " + expression(propagated.operand());
      }
      case Expr::Kind::Attempt: {
        const auto& attempt = static_cast<const AttemptExpr&>(expr);
        if (attempt.form() == AttemptForm::Grouped)
          return std::string("attempt { ... } fetch_error { ... }");
        if (attempt.form() == AttemptForm::Bubble)
          return "attempt " + expression(attempt.subject());
        return "attempt " + expression(attempt.subject()) + " fetch_error { ... }";
      }
      case Expr::Kind::Is: {
        const auto& test = static_cast<const IsExpr&>(expr);
        if (test.pattern() != nullptr)
          return expression(test.subject()) + " is " +
                 pattern_spelling(*test.pattern());
        std::string text = expression(test.subject()) + " is " + test.adt_name() +
                           "." + test.variant_name();
        if (!test.bindings().empty()) {
          text += "(";
          for (std::size_t index = 0; index < test.bindings().size(); ++index) {
            if (index != 0) text += ", ";
            const SwitchPatternBinding& binding = test.bindings()[index];
            if (binding.has_explicit_type)
              text += binding.type.to_string() + " ";
            text += binding.name;
          }
          text += ")";
        }
        return text;
      }
      case Expr::Kind::Closure: {
        const auto& closure = static_cast<const ClosureExpr&>(expr);
        std::string text = "fn (";
        for (std::size_t index = 0; index < closure.parameters().size(); ++index) {
          if (index != 0) text += ", ";
          text += closure.parameters()[index].name + ": " +
                  closure.parameters()[index].type.to_string();
        }
        text += ")";
        if (closure.has_return_annotation())
          text += " -> " + closure.return_type().to_string();
        return text + " { ... }";
      }
      case Expr::Kind::Launch: {
        const auto& launched = static_cast<const LaunchExpr&>(expr);
        return std::string(launched.is_io_pool() ? "launch_io " : "launch ") +
               expression(launched.call());
      }
      case Expr::Kind::Cast: {
        const auto& cast = static_cast<const CastExpr&>(expr);
        return "(" + expression(cast.operand()) + " as " + cast.target_type().to_string() + ")";
      }
      case Expr::Kind::Conditional: {
        const auto& conditional = static_cast<const ConditionalExpr&>(expr);
        return "(" + expression(conditional.condition()) + " ? " +
               expression(conditional.then_value()) + " : " +
               expression(conditional.else_value()) + ")";
      }
      case Expr::Kind::Match: {
        const auto& match = static_cast<const MatchExpr&>(expr);
        std::string text = "match " + expression(match.subject()) + " {";
        for (std::size_t index = 0; index < match.arms().size(); ++index) {
          if (index != 0) text += ",";
          text += " ";
          const MatchArm& arm = match.arms()[index];
          if (arm.pattern) {
            text += pattern_spelling(*arm.pattern);
          } else if (arm.is_wildcard) {
            text += "_";
          } else if (arm.is_variant_pattern) {
            if (!arm.pattern_enum_name.empty())
              text += arm.pattern_enum_name + ".";
            text += arm.pattern_variant_name;
            if (!arm.pattern_bindings.empty()) {
              text += "(";
              for (std::size_t b = 0; b < arm.pattern_bindings.size(); ++b) {
                if (b != 0) text += ", ";
                const MatchPatternBinding& binding = arm.pattern_bindings[b];
                if (binding.has_explicit_type)
                  text += binding.type.to_string() + " ";
                text += binding.name;
              }
              text += ")";
            }
          } else if (arm.label) {
            text += expression(*arm.label);
          }
          if (arm.guard) text += " if " + expression(*arm.guard);
          text += " => " + expression(*arm.body);
        }
        return text + " }";
      }
    }
    return "<unknown>";
  }

  std::ostringstream out_;
  int depth_ = 0;
};

}  // namespace

std::string print_program(const Program& program) {
  Printer printer;
  return printer.print(program);
}

std::string print_ast(const Program& program) {
  return print_program(program);
}

}  // namespace nirq
