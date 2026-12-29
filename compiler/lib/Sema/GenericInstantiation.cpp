// Monomorphization: copying a generic function body for one concrete set of type
// arguments. See the header for why the copy is produced rather than checking the
// template repeatedly in place.
#include "nirqoba/Sema/GenericInstantiation.h"

#include <cctype>
#include <utility>

namespace nirq {

namespace {

Type substitute_type_impl(const Type& type, const TypeSubstitution& substitution,
                          const ValueSubstitution& value_substitution) {
  if (!type.is_valid()) return type;
  // An associated-type projection can be fixed directly by a `where` binding
  // (`T::Item` under `T: Iterator<Item = int>`) or have its owner rewritten when
  // the owner is a type variable (`T::Item` with `T = IntList`).
  if (type.is_associated_type()) {
    const std::string projection =
        type.associated_owner() + "::" + type.associated_member();
    const auto direct = substitution.find(projection);
    if (direct != substitution.end()) return direct->second;
    const auto owner = substitution.find(type.associated_owner());
    if (owner != substitution.end()) {
      const Type& mapped = owner->second;
      const std::string mapped_owner =
          mapped.is_struct() ? mapped.struct_name() : mapped.to_string();
      return Type::associated_type(mapped_owner, type.associated_member());
    }
    return type;
  }
  // A type variable is a bare named type: the parser cannot tell `T` from a struct
  // it has not seen yet, and both reach Sema as a struct type with no arguments and
  // no layout. Only the substitution table can say which one this is.
  if (type.is_struct() && !type.has_type_arguments() && type.struct_fields().empty()) {
    const auto found = substitution.find(type.struct_name());
    if (found != substitution.end()) return found->second;
    return type;
  }
  if (type.has_type_arguments()) {
    std::vector<Type> new_args;
    new_args.reserve(type.type_arguments().size());
    for (const Type& argument : type.type_arguments())
      new_args.push_back(substitute_type_impl(argument, substitution, value_substitution));
    // An enum instance carries its kind and payload variants; only a generic
    // spelling waiting for resolution is rebuilt as a placeholder.
    if (type.is_adt())
      return Type::adt_type(type.adt_name(), type.adt_variants(),
                            type.generic_base_name(), std::move(new_args));
    if (type.is_struct() && !type.struct_fields().empty()) {
      std::vector<std::pair<std::string, Type>> fields;
      fields.reserve(type.struct_fields().size());
      for (const auto& field : type.struct_fields()) {
        fields.emplace_back(
            field.first, substitute_type_impl(field.second, substitution, value_substitution));
      }
      return Type::struct_type(type.struct_name(), std::move(fields),
                               type.generic_base_name(), std::move(new_args),
                               type.is_repr_c());
    }
    return Type::generic_type(type.generic_base_name(), std::move(new_args));
  }
  if (type.is_array()) {
    const Type element = substitute_type_impl(type.element_type(), substitution,
                                              value_substitution);
    if (type.is_symbolic_array()) {
      const auto found = value_substitution.find(type.array_length_symbol());
      if (found != value_substitution.end() && found->second >= 0)
        return Type::array_type(element, static_cast<std::size_t>(found->second));
      return Type::symbolic_array_type(element, type.array_length_symbol());
    }
    return Type::array_type(element, type.array_length());
  }
  if (type.is_dynamic_array())
    return Type::dynamic_array_type(
        substitute_type_impl(type.element_type(), substitution, value_substitution));
  if (type.is_owned_array())
    return Type::owned_array_type(
        substitute_type_impl(type.element_type(), substitution, value_substitution));
  if (type.is_owned_pointer())
    return type.resource_domain().empty()
               ? Type::owned_pointer_type(
                     substitute_type_impl(type.element_type(), substitution, value_substitution))
               : Type::owned_pointer_type(
                     substitute_type_impl(type.element_type(), substitution, value_substitution),
                     type.resource_domain());
  if (type.is_shared_pointer())
    return Type::shared_pointer_type(
        substitute_type_impl(type.element_type(), substitution, value_substitution));
  if (type.is_array_view())
    return Type::array_view_type(
        substitute_type_impl(type.element_type(), substitution, value_substitution));
  if (type.is_pointer()) {
    const Type element = substitute_type_impl(type.element_type(), substitution, value_substitution);
    return type.is_readonly_reference()
               ? Type::readonly_reference_type(element)
               : Type::pointer_type(element);
  }
  if (type.is_managed_pointer())
    return Type::managed_pointer_type(
        substitute_type_impl(type.element_type(), substitution, value_substitution));
  if (type.is_soa())
    return Type::soa_type(substitute_type_impl(type.element_type(), substitution, value_substitution));
  if (type.is_task())
    return Type::task_type(substitute_type_impl(type.element_type(), substitution, value_substitution));
  if (type.is_channel())
    return Type::channel_type(substitute_type_impl(type.element_type(), substitution, value_substitution));
  if (type.is_stream())
    return Type::stream_type(substitute_type_impl(type.element_type(), substitution, value_substitution));
  if (type.is_tuple()) {
    std::vector<Type> elements;
    elements.reserve(type.tuple_elements().size());
    for (const Type& element : type.tuple_elements())
      elements.push_back(substitute_type_impl(element, substitution, value_substitution));
    return Type::tuple_type(std::move(elements));
  }
  if (type.is_function() && !type.is_any_function()) {
    std::vector<Type> parameters;
    parameters.reserve(type.function_parameters().size());
    for (const Type& parameter : type.function_parameters())
      parameters.push_back(substitute_type_impl(parameter, substitution, value_substitution));
    return Type::function_type(
        std::move(parameters),
        substitute_type_impl(type.function_return_type(), substitution, value_substitution));
  }
  return type;
}
}  // namespace

Type substitute_type_variables(const Type& type, const TypeSubstitution& substitution) {
  static const ValueSubstitution kNoValues;
  return substitute_type_impl(type, substitution, kNoValues);
}

Type substitute_type_variables(const Type& type, const TypeSubstitution& substitution,
                               const ValueSubstitution& value_substitution) {
  return substitute_type_impl(type, substitution, value_substitution);
}

namespace {

struct Substitution {
  const TypeSubstitution& types;
  const ValueSubstitution& values;
};

StmtPtr clone_statement(const Stmt& source, const Substitution& substitution);
ExprPtr clone_expression(const Expr& source, const Substitution& substitution);

Type clone_type(const Type& type, const Substitution& substitution) {
  return substitute_type_impl(type, substitution.types, substitution.values);
}

std::vector<Parameter> clone_parameters(const std::vector<Parameter>& source,
                                        const Substitution& substitution) {
  std::vector<Parameter> copy;
  copy.reserve(source.size());
  for (const Parameter& parameter : source) {
    Parameter cloned = parameter;
    cloned.type = clone_type(parameter.type, substitution);
    copy.push_back(std::move(cloned));
  }
  return copy;
}

std::vector<ExprPtr> clone_expressions(const std::vector<ExprPtr>& source,
                                       const Substitution& substitution) {
  std::vector<ExprPtr> copy;
  copy.reserve(source.size());
  for (const ExprPtr& expression : source) {
    if (!expression) {
      copy.push_back(nullptr);
      continue;
    }
    copy.push_back(clone_expression(*expression, substitution));
  }
  return copy;
}

std::unique_ptr<BlockStmt> clone_block(const BlockStmt& source,
                                       const Substitution& substitution) {
  auto copy = std::make_unique<BlockStmt>(source.location());
  copy->statements().reserve(source.statements().size());
  for (const StmtPtr& statement : source.statements()) {
    if (!statement) continue;
    copy->statements().push_back(clone_statement(*statement, substitution));
  }
  return copy;
}

std::vector<SwitchPatternBinding> clone_bindings(
    const std::vector<SwitchPatternBinding>& source, const Substitution& substitution) {
  std::vector<SwitchPatternBinding> copy;
  copy.reserve(source.size());
  for (const SwitchPatternBinding& binding : source) {
    SwitchPatternBinding cloned = binding;
    cloned.type = clone_type(binding.type, substitution);
    // The cleanup a binding installs is a Sema result; a fresh instance has not
    // been checked yet, so the copy starts without one.
    cloned.cleanup_callee.clear();
    copy.push_back(std::move(cloned));
  }
  return copy;
}

PatternPtr clone_pattern(const Pattern& source, const Substitution& substitution) {
  auto copy = std::make_unique<Pattern>(source.kind, source.location);
  copy->binding.type = clone_type(source.binding.type, substitution);
  copy->binding.has_explicit_type = source.binding.has_explicit_type;
  copy->binding.shorthand = source.binding.shorthand;
  copy->binding.name = source.binding.name;
  copy->binding.location = source.binding.location;
  // The cleanup a binding installs is a Sema result; the fresh instance has not
  // been checked yet, so the copy starts without one.
  copy->binding.cleanup_callee.clear();
  if (source.subpattern)
    copy->subpattern = clone_pattern(*source.subpattern, substitution);
  copy->literal_expr = source.literal_expr
                           ? clone_expression(*source.literal_expr, substitution)
                           : nullptr;
  copy->literal_kind = source.literal_kind;
  copy->int_value = source.int_value;
  copy->float_value = source.float_value;
  copy->bool_value = source.bool_value;
  copy->string_value = source.string_value;
  copy->enum_type_name = source.enum_type_name;
  copy->enum_variant_name = source.enum_variant_name;
  copy->resolved_adt_tag = source.resolved_adt_tag;
  copy->resolved_enum_value = source.resolved_enum_value;
  copy->label_key = source.label_key;
  copy->resolved_type = clone_type(source.resolved_type, substitution);
  copy->pattern_enum_name = source.pattern_enum_name;
  copy->pattern_type_args.reserve(source.pattern_type_args.size());
  for (const Type& argument : source.pattern_type_args)
    copy->pattern_type_args.push_back(clone_type(argument, substitution));
  copy->pattern_variant_name = source.pattern_variant_name;
  copy->has_parens = source.has_parens;
  copy->elements.reserve(source.elements.size());
  for (const PatternPtr& element : source.elements)
    copy->elements.push_back(element ? clone_pattern(*element, substitution) : nullptr);
  copy->struct_name = source.struct_name;
  copy->fields.reserve(source.fields.size());
  for (const PatternField& field : source.fields) {
    PatternField cloned;
    cloned.name = field.name;
    cloned.location = field.location;
    cloned.pattern = field.pattern ? clone_pattern(*field.pattern, substitution)
                                   : nullptr;
    cloned.field_index = field.field_index;
    copy->fields.push_back(std::move(cloned));
  }
  copy->has_rest = source.has_rest;
  copy->rest_index = source.rest_index;
  if (source.range_lower)
    copy->range_lower = clone_pattern(*source.range_lower, substitution);
  if (source.range_upper)
    copy->range_upper = clone_pattern(*source.range_upper, substitution);
  copy->range_inclusive = source.range_inclusive;
  copy->range_low = source.range_low;
  copy->range_high = source.range_high;
  copy->resolved_field_index = source.resolved_field_index;
  return copy;
}

std::vector<SwitchCase> clone_cases(const std::vector<SwitchCase>& source,
                                    const Substitution& substitution) {
  std::vector<SwitchCase> copy;
  copy.reserve(source.size());
  for (const SwitchCase& arm : source) {
    SwitchCase cloned;
    cloned.pattern =
        arm.pattern ? clone_pattern(*arm.pattern, substitution) : nullptr;
    cloned.is_default = arm.is_default;
    cloned.guard = arm.guard ? clone_expression(*arm.guard, substitution) : nullptr;
    cloned.label = arm.label ? clone_expression(*arm.label, substitution) : nullptr;
    cloned.is_adt_pattern = arm.is_adt_pattern;
    cloned.pattern_enum_name = arm.pattern_enum_name;
    cloned.pattern_type_args.reserve(arm.pattern_type_args.size());
    for (const Type& argument : arm.pattern_type_args)
      cloned.pattern_type_args.push_back(clone_type(argument, substitution));
    cloned.pattern_variant_name = arm.pattern_variant_name;
    cloned.pattern_location = arm.pattern_location;
    cloned.pattern_bindings = clone_bindings(arm.pattern_bindings, substitution);
    cloned.resolved_adt_tag = arm.resolved_adt_tag;
    cloned.body = arm.body ? clone_block(*arm.body, substitution) : nullptr;
    copy.push_back(std::move(cloned));
  }
  return copy;
}

std::vector<AttemptArm> clone_arms(const std::vector<AttemptArm>& source,
                                   const Substitution& substitution) {
  std::vector<AttemptArm> copy;
  copy.reserve(source.size());
  for (const AttemptArm& arm : source) {
    AttemptArm cloned;
    cloned.variants = arm.variants;
    cloned.is_default = arm.is_default;
    cloned.body = arm.body ? clone_statement(*arm.body, substitution) : nullptr;
    cloned.location = arm.location;
    copy.push_back(std::move(cloned));
  }
  return copy;
}

std::unique_ptr<CallExpr> clone_call_as_call(const CallExpr& source,
                                             const Substitution& substitution) {
  auto cloned = clone_expression(source, substitution);
  return std::unique_ptr<CallExpr>(static_cast<CallExpr*>(cloned.release()));
}

void copy_call_metadata(CallExpr& copy, const CallExpr& source,
                        const Substitution& substitution) {
  if (source.has_generic_argument())
    copy.set_generic_argument(clone_type(source.generic_argument(), substitution));
  std::vector<Type> type_arguments;
  type_arguments.reserve(source.type_arguments().size());
  for (const Type& argument : source.type_arguments())
    type_arguments.push_back(clone_type(argument, substitution));
  copy.set_type_arguments(std::move(type_arguments));
  std::vector<Type> method_type_arguments;
  method_type_arguments.reserve(source.method_type_arguments().size());
  for (const Type& argument : source.method_type_arguments())
    method_type_arguments.push_back(clone_type(argument, substitution));
  copy.set_method_type_arguments(std::move(method_type_arguments));
  copy.set_value_arguments(clone_expressions(source.value_arguments(), substitution));
  copy.set_generic_argument_order(source.generic_argument_order());
}

ExprPtr clone_expression(const Expr& source, const Substitution& substitution) {
  const SourceLocation& location = source.location();
  switch (source.kind()) {
    case Expr::Kind::IntegerLiteral: {
      const auto& literal = static_cast<const IntegerLiteralExpr&>(source);
      return std::make_unique<IntegerLiteralExpr>(
          location, literal.value(), literal.suffix(), literal.is_null_pointer(),
          literal.exceeds_signed_range());
    }
    case Expr::Kind::FloatLiteral: {
      const auto& literal = static_cast<const FloatLiteralExpr&>(source);
      return std::make_unique<FloatLiteralExpr>(location, literal.value(),
                                                literal.suffix());
    }
    case Expr::Kind::CharLiteral:
      return std::make_unique<CharLiteralExpr>(
          location, static_cast<const CharLiteralExpr&>(source).value());
    case Expr::Kind::StringLiteral:
      return std::make_unique<StringLiteralExpr>(
          location, static_cast<const StringLiteralExpr&>(source).value());
    case Expr::Kind::BoolLiteral:
      return std::make_unique<BoolLiteralExpr>(
          location, static_cast<const BoolLiteralExpr&>(source).value());
    case Expr::Kind::ArrayLiteral: {
      const auto& literal = static_cast<const ArrayLiteralExpr&>(source);
      return std::make_unique<ArrayLiteralExpr>(
          location, clone_expressions(literal.elements(), substitution));
    }
    case Expr::Kind::TupleLiteral: {
      const auto& literal = static_cast<const TupleLiteralExpr&>(source);
      return std::make_unique<TupleLiteralExpr>(
          location, clone_expressions(literal.elements(), substitution));
    }
    case Expr::Kind::Index: {
      const auto& index = static_cast<const IndexExpr&>(source);
      return std::make_unique<IndexExpr>(location,
                                         clone_expression(index.base(), substitution),
                                         clone_expression(index.index(), substitution));
    }
    case Expr::Kind::MemberAccess: {
      const auto& access = static_cast<const MemberAccessExpr&>(source);
      auto access_copy = std::make_unique<MemberAccessExpr>(
          location, clone_expression(access.base(), substitution), access.member(),
          access.tuple_index());
      // A type argument written on the member (`Box<T>.None`) is a type this
      // instance has to substitute too.
      std::vector<Type> type_arguments;
      type_arguments.reserve(access.type_arguments().size());
      for (const Type& argument : access.type_arguments())
        type_arguments.push_back(clone_type(argument, substitution));
      access_copy->set_type_arguments(std::move(type_arguments));
      return access_copy;
    }
    case Expr::Kind::StructInit: {
      const auto& init = static_cast<const StructInitExpr&>(source);
      std::unique_ptr<StructInitExpr> copy;
      if (init.is_uninitialized()) {
        copy = std::make_unique<StructInitExpr>(location, init.struct_name());
      } else if (init.is_positional()) {
        copy = std::make_unique<StructInitExpr>(
            location, init.struct_name(),
            clone_expressions(init.positional_inits(), substitution));
      } else {
        std::vector<std::pair<std::string, ExprPtr>> fields;
        fields.reserve(init.field_inits().size());
        for (const auto& field : init.field_inits())
          fields.emplace_back(field.first,
                              clone_expression(*field.second, substitution));
        copy = std::make_unique<StructInitExpr>(location, init.struct_name(),
                                                std::move(fields));
      }
      std::vector<Type> type_arguments;
      type_arguments.reserve(init.type_arguments().size());
      for (const Type& argument : init.type_arguments())
        type_arguments.push_back(clone_type(argument, substitution));
      copy->set_type_arguments(std::move(type_arguments));
      return copy;
    }
    case Expr::Kind::Name: {
      const auto& name = static_cast<const NameExpr&>(source);
      const auto found = substitution.values.find(name.name());
      if (found != substitution.values.end())
        return std::make_unique<IntegerLiteralExpr>(location, found->second);
      return std::make_unique<NameExpr>(location, name.name());
    }
    case Expr::Kind::Readonly: {
      const auto& readonly = static_cast<const ReadonlyExpr&>(source);
      return std::make_unique<ReadonlyExpr>(
          location, clone_expression(readonly.operand(), substitution));
    }
    case Expr::Kind::Old: {
      const auto& old = static_cast<const OldExpr&>(source);
      return std::make_unique<OldExpr>(
          location, clone_expression(old.operand(), substitution));
    }
    case Expr::Kind::Result:
      return std::make_unique<ResultExpr>(location);
    case Expr::Kind::Call: {
      const auto& call = static_cast<const CallExpr&>(source);
      std::vector<ExprPtr> arguments =
          clone_expressions(call.arguments(), substitution);
      if (call.is_indirect_call() && call.callee_expr() != nullptr) {
        auto copy = std::make_unique<CallExpr>(
            location, clone_expression(*call.callee_expr(), substitution),
            std::move(arguments));
        copy_call_metadata(*copy, call, substitution);
        return copy;
      }
      if (call.receiver() != nullptr) {
        auto copy = std::make_unique<CallExpr>(
            location, clone_expression(*call.receiver(), substitution), call.callee(),
            std::move(arguments));
        copy_call_metadata(*copy, call, substitution);
        return copy;
      }
      auto copy = std::make_unique<CallExpr>(location, call.callee(),
                                             std::move(arguments));
      // `memory.allocate<T>(n)` and `sizeof(T)` carry their type as a generic
      // argument; a call inside a generic body has to substitute it like any other
      // written type, or the instance would allocate a type variable's storage.
      copy_call_metadata(*copy, call, substitution);
      return copy;
    }
    case Expr::Kind::Unary: {
      const auto& unary = static_cast<const UnaryExpr&>(source);
      return std::make_unique<UnaryExpr>(
          location, unary.op(), clone_expression(unary.operand(), substitution));
    }
    case Expr::Kind::Binary: {
      const auto& binary = static_cast<const BinaryExpr&>(source);
      return std::make_unique<BinaryExpr>(
          location, binary.op(), clone_expression(binary.lhs(), substitution),
          clone_expression(binary.rhs(), substitution));
    }
    case Expr::Kind::Cast: {
      const auto& cast = static_cast<const CastExpr&>(source);
      return std::make_unique<CastExpr>(
          location, clone_expression(cast.operand(), substitution),
          clone_type(cast.target_type(), substitution));
    }
    case Expr::Kind::Conditional: {
      const auto& conditional = static_cast<const ConditionalExpr&>(source);
      return std::make_unique<ConditionalExpr>(
          location, clone_expression(conditional.condition(), substitution),
          clone_expression(conditional.then_value(), substitution),
          clone_expression(conditional.else_value(), substitution));
    }
    case Expr::Kind::Await: {
      const auto& await = static_cast<const AwaitExpr&>(source);
      return std::make_unique<AwaitExpr>(
          location, clone_expression(await.operand(), substitution));
    }
    case Expr::Kind::Launch: {
      const auto& launch = static_cast<const LaunchExpr&>(source);
      return std::make_unique<LaunchExpr>(
          location, clone_call_as_call(launch.call(), substitution), launch.is_io_pool());
    }
    case Expr::Kind::Closure: {
      const auto& closure = static_cast<const ClosureExpr&>(source);
      return std::make_unique<ClosureExpr>(
          location, clone_parameters(closure.parameters(), substitution),
          clone_type(closure.return_type(), substitution),
          clone_block(closure.body(), substitution));
    }
    case Expr::Kind::Is: {
      const auto& is = static_cast<const IsExpr&>(source);
      auto copy = std::make_unique<IsExpr>(
          location, clone_expression(is.subject(), substitution), is.adt_name(),
          is.variant_name(), clone_bindings(is.bindings(), substitution));
      if (is.pattern() != nullptr)
        copy->pattern_ref() = clone_pattern(*is.pattern(), substitution);
      copy->set_resolved_tag(is.resolved_tag());
      return copy;
    }
    case Expr::Kind::Match: {
      const auto& match = static_cast<const MatchExpr&>(source);
      std::vector<MatchArm> arms;
      arms.reserve(match.arms().size());
      for (const MatchArm& arm : match.arms()) {
        MatchArm copy;
        copy.pattern =
            arm.pattern ? clone_pattern(*arm.pattern, substitution) : nullptr;
        copy.is_wildcard = arm.is_wildcard;
        copy.is_variant_pattern = arm.is_variant_pattern;
        copy.pattern_enum_name = arm.pattern_enum_name;
        for (const Type& argument : arm.pattern_type_args)
          copy.pattern_type_args.push_back(clone_type(argument, substitution));
        copy.pattern_variant_name = arm.pattern_variant_name;
        copy.pattern_location = arm.pattern_location;
        for (const MatchPatternBinding& binding : arm.pattern_bindings) {
          MatchPatternBinding cloned;
          cloned.type = clone_type(binding.type, substitution);
          cloned.has_explicit_type = binding.has_explicit_type;
          cloned.name = binding.name;
          cloned.location = binding.location;
          cloned.cleanup_callee = binding.cleanup_callee;
          copy.pattern_bindings.push_back(std::move(cloned));
        }
        copy.resolved_adt_tag = arm.resolved_adt_tag;
        copy.resolved_enum_value = arm.resolved_enum_value;
        copy.label = arm.label ? clone_expression(*arm.label, substitution)
                               : nullptr;
        copy.label_key = arm.label_key;
        copy.guard = arm.guard ? clone_expression(*arm.guard, substitution)
                               : nullptr;
        copy.body = clone_expression(*arm.body, substitution);
        arms.push_back(std::move(copy));
      }
      auto cloned = std::make_unique<MatchExpr>(
          location, clone_expression(match.subject(), substitution),
          std::move(arms));
      cloned->set_consumes_adt_subject(match.consumes_adt_subject());
      return cloned;
    }
    case Expr::Kind::Propagate: {
      const auto& propagated = static_cast<const PropagateExpr&>(source);
      auto copy = std::make_unique<PropagateExpr>(
          location, clone_expression(propagated.operand(), substitution));
      if (propagated.has_conversion_symbol())
        copy->set_conversion_symbol(propagated.conversion_symbol());
      return copy;
    }
    case Expr::Kind::Attempt: {
      const auto& attempt = static_cast<const AttemptExpr&>(source);
      switch (attempt.form()) {
        case AttemptForm::Inline:
          return std::make_unique<AttemptExpr>(
              location, clone_expression(attempt.subject(), substitution),
              clone_arms(attempt.arms(), substitution));
        case AttemptForm::Grouped:
          return std::make_unique<AttemptExpr>(
              location, clone_block(attempt.body(), substitution),
              clone_arms(attempt.arms(), substitution));
        case AttemptForm::Bubble:
          return std::make_unique<AttemptExpr>(
              location, clone_expression(attempt.subject(), substitution));
      }
      break;
    }
  }
  // A new expression kind has to be handled above: instantiating a generic
  // function whose body holds one would otherwise drop it silently.
  return nullptr;
}

StmtPtr clone_statement(const Stmt& source, const Substitution& substitution) {
  const SourceLocation& location = source.location();
  switch (source.kind()) {
    case Stmt::Kind::Block:
      return clone_block(static_cast<const BlockStmt&>(source), substitution);
    case Stmt::Kind::VariableDeclaration: {
      const auto& declaration = static_cast<const VariableDeclarationStmt&>(source);
      auto copy = std::make_unique<VariableDeclarationStmt>(
          location, declaration.binding(), declaration.name(),
          declaration.has_annotation(),
          declaration.has_annotation() ? clone_type(declaration.annotation(), substitution)
                                       : Type{},
          clone_expression(declaration.initializer(), substitution),
          declaration.is_nullable());
      if (declaration.is_sealed()) copy->set_sealed(true);
      if (declaration.is_register()) copy->set_register(true);
      return copy;
    }
    case Stmt::Kind::Seal: {
      return std::make_unique<SealStmt>(
          location, static_cast<const SealStmt&>(source).name());
    }
    case Stmt::Kind::Destructuring: {
      const auto& destructuring = static_cast<const DestructuringStmt&>(source);
      if (destructuring.pattern_ptr() != nullptr) {
        return std::make_unique<DestructuringStmt>(
            location, destructuring.binding(),
            clone_pattern(*destructuring.pattern_ptr(), substitution),
            clone_expression(destructuring.value(), substitution));
      }
      return std::make_unique<DestructuringStmt>(
          location, destructuring.binding(), destructuring.names(),
          clone_expression(destructuring.value(), substitution));
    }
    case Stmt::Kind::Assignment: {
      const auto& assignment = static_cast<const AssignmentStmt&>(source);
      return std::make_unique<AssignmentStmt>(
          location, clone_expression(assignment.target(), substitution),
          clone_expression(assignment.value(), substitution));
    }
    case Stmt::Kind::CompoundAssignment: {
      const auto& assignment = static_cast<const CompoundAssignmentStmt&>(source);
      return std::make_unique<CompoundAssignmentStmt>(
          location, assignment.op(), clone_expression(assignment.target(), substitution),
          clone_expression(assignment.value(), substitution));
    }
    case Stmt::Kind::If: {
      const auto& branch = static_cast<const IfStmt&>(source);
      return std::make_unique<IfStmt>(
          location, clone_expression(branch.condition(), substitution),
          clone_block(branch.then_branch(), substitution),
          branch.has_else() ? clone_statement(*branch.else_branch(), substitution)
                            : nullptr);
    }
    case Stmt::Kind::While: {
      const auto& loop = static_cast<const WhileStmt&>(source);
      return std::make_unique<WhileStmt>(
          location, clone_expression(loop.condition(), substitution),
          clone_block(loop.body(), substitution));
    }
    case Stmt::Kind::For: {
      const auto& loop = static_cast<const ForStmt&>(source);
      return std::make_unique<ForStmt>(
          location,
          loop.has_initializer() ? clone_statement(*loop.initializer(), substitution)
                                 : nullptr,
          loop.has_condition() ? clone_expression(*loop.condition(), substitution)
                               : nullptr,
          loop.has_step() ? clone_statement(*loop.step(), substitution) : nullptr,
          clone_block(loop.body(), substitution));
    }
    case Stmt::Kind::ForIn: {
      const auto& loop = static_cast<const ForInStmt&>(source);
      return std::make_unique<ForInStmt>(
          location, loop.item_name(), loop.item_location(),
          clone_expression(loop.container(), substitution),
          clone_block(loop.body(), substitution));
    }
    case Stmt::Kind::Switch: {
      const auto& statement = static_cast<const SwitchStmt&>(source);
      return std::make_unique<SwitchStmt>(
          location, clone_expression(statement.subject(), substitution),
          clone_cases(statement.cases(), substitution));
    }
    case Stmt::Kind::Match: {
      const auto& statement = static_cast<const MatchStmt&>(source);
      std::vector<MatchStmtArm> arms;
      arms.reserve(statement.arms().size());
      for (const MatchStmtArm& arm : statement.arms()) {
        MatchStmtArm copy;
        copy.pattern = arm.pattern
                           ? clone_pattern(*arm.pattern, substitution)
                           : nullptr;
        copy.pattern_location = arm.pattern_location;
        copy.guard = arm.guard
                         ? clone_expression(*arm.guard, substitution)
                         : nullptr;
        copy.body = arm.body ? clone_block(*arm.body, substitution) : nullptr;
        arms.push_back(std::move(copy));
      }
      auto copy = std::make_unique<MatchStmt>(
          location, clone_expression(statement.subject(), substitution),
          std::move(arms));
      copy->set_consumes_adt_subject(statement.consumes_adt_subject());
      copy->set_exhaustive(statement.exhaustive());
      return copy;
    }
    case Stmt::Kind::DoWhile: {
      const auto& loop = static_cast<const DoWhileStmt&>(source);
      return std::make_unique<DoWhileStmt>(
          location, clone_block(loop.body(), substitution),
          clone_expression(loop.condition(), substitution));
    }
    case Stmt::Kind::Goto:
      return std::make_unique<GotoStmt>(
          location, static_cast<const GotoStmt&>(source).label());
    case Stmt::Kind::Label: {
      const auto& label = static_cast<const LabelStmt&>(source);
      return std::make_unique<LabelStmt>(
          location, label.name(),
          label.body() ? clone_statement(*label.body(), substitution) : nullptr);
    }
    case Stmt::Kind::Break:
      return std::make_unique<BreakStmt>(location);
    case Stmt::Kind::Continue:
      return std::make_unique<ContinueStmt>(location);
    case Stmt::Kind::Return: {
      const auto& statement = static_cast<const ReturnStmt&>(source);
      return std::make_unique<ReturnStmt>(
          location, statement.has_value()
                        ? clone_expression(*statement.value(), substitution)
                        : nullptr);
    }
    case Stmt::Kind::Fallback:
      return std::make_unique<FallbackStmt>(
          location, clone_expression(
                        static_cast<const FallbackStmt&>(source).value(), substitution));
    case Stmt::Kind::Resolve:
      return std::make_unique<ResolveStmt>(
          location, clone_expression(static_cast<const ResolveStmt&>(source).value(),
                                     substitution));
    case Stmt::Kind::DeferredCleanup: {
      const auto& statement = static_cast<const DeferredCleanupStmt&>(source);
      return std::make_unique<DeferredCleanupStmt>(
          location, clone_expression(statement.expression(), substitution));
    }
    case Stmt::Kind::TaskScope:
      return std::make_unique<TaskScopeStmt>(
          location,
          clone_block(static_cast<const TaskScopeStmt&>(source).body(), substitution));
    case Stmt::Kind::StreamFor: {
      const auto& loop = static_cast<const StreamForStmt&>(source);
      return std::make_unique<StreamForStmt>(
          location, loop.item_name(), loop.item_location(), loop.stream_name(),
          clone_block(loop.body(), substitution));
    }
    case Stmt::Kind::Timeout: {
      const auto& statement = static_cast<const TimeoutStmt&>(source);
      return std::make_unique<TimeoutStmt>(
          location, clone_expression(statement.duration(), substitution),
          clone_block(statement.body(), substitution));
    }
    case Stmt::Kind::Verify: {
      const auto& verify = static_cast<const VerifyStmt&>(source);
      std::vector<VerifyClause> clauses;
      clauses.reserve(verify.clauses().size());
      for (const VerifyClause& clause : verify.clauses()) {
        VerifyClause copy;
        copy.kind = clause.kind;
        copy.scope = clause.scope;
        copy.mode = clause.mode;
        copy.location = clause.location;
        copy.condition_location = clause.condition_location;
        copy.source_text = clause.source_text;
        copy.condition = clone_expression(*clause.condition, substitution);
        clauses.push_back(std::move(copy));
      }
      auto cloned = std::make_unique<VerifyStmt>(location, std::move(clauses));
      cloned->set_standalone_reject(verify.is_standalone_reject());
      cloned->set_mode(verify.mode());
      return cloned;
    }
    case Stmt::Kind::Expression:
      return std::make_unique<ExprStmt>(
          location, clone_expression(static_cast<const ExprStmt&>(source).expr(),
                                     substitution));
  }
  return nullptr;
}

}  // namespace

std::unique_ptr<FunctionDecl> instantiate_generic_function(
    const FunctionDecl& source, std::string instance_name,
    const TypeSubstitution& type_substitution,
    const ValueSubstitution& value_substitution) {
  const Substitution substitution{type_substitution, value_substitution};
  auto instance = std::make_unique<FunctionDecl>(
      clone_type(source.return_type(), substitution), std::move(instance_name),
      clone_parameters(source.parameters(), substitution),
      source.has_body() ? clone_block(source.body(), substitution) : nullptr,
      source.location(), source.visibility(), source.returns_shared(),
      source.return_resource_domain(), source.return_borrow_parameter(),
      source.returns_mutable_borrow(), source.is_external());
  // The copy is concrete: it declares no type or value variables and carries no
  // bounds, so every later stage treats it as a function somebody wrote by hand.
  instance->set_async(source.is_async());
  instance->set_comptime(source.is_comptime());
  instance->copy_requires_from(source);
  instance->copy_resource_annotations_from(source);
  if (source.capability_exempt()) instance->set_capability_exempt();
  return instance;
}

std::unique_ptr<FunctionDecl> instantiate_generic_function(
    const FunctionDecl& source, std::string instance_name,
    const TypeSubstitution& substitution) {
  static const ValueSubstitution kNoValues;
  return instantiate_generic_function(source, std::move(instance_name), substitution,
                                      kNoValues);
}

}  // namespace nirq
