#!/usr/bin/env python3
"""Phase 16b source edits: standard-library builtins for the MVP baseline.

Every replacement asserts that its anchor occurs exactly once, so a drifted file
fails loudly instead of being edited in the wrong place. Files are rewritten with
their original line endings.
"""

from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def patch(relative_path, replacements):
    path = ROOT / relative_path
    text = path.read_text(encoding="utf-8")
    crlf = "\r\n" in text
    working = text.replace("\r\n", "\n")
    for old, new in replacements:
        count = working.count(old)
        if count != 1:
            raise SystemExit(
                f"{relative_path}: anchor found {count} times, expected 1:\n{old[:120]}"
            )
        working = working.replace(old, new)
    if crlf:
        working = working.replace("\n", "\r\n")
    path.write_text(working, encoding="utf-8", newline="")
    print(f"patched {relative_path}")


TYPE_CHECKER = "compiler/lib/Sema/TypeChecker.cpp"
TIR_TO_MLIR = "compiler/lib/Lowering/TirToMlir.cpp"

# ---------------------------------------------------------------- TypeChecker
checker_edits = []

# 1. Producers that yield something the language owns.
checker_edits.append((
    """         callee == "string.concat" || callee == "string.slice" ||
         callee == "string.from_int" || callee == "string.from_float";""",
    """         callee == "string.concat" || callee == "string.slice" ||
         callee == "string.from_int" || callee == "string.from_float" ||
         callee == "string.trim" || callee == "string.builder" ||
         callee == "string.builder_build" || callee == "input";""",
))

# 2. And the cleanup each of those producers pairs with.
checker_edits.append((
    """  if (callee == "mutex.create") return "mutex.destroy";""",
    """  if (callee == "mutex.create") return "mutex.destroy";
  // A builder owns CRT working storage that no language value aliases, so its
  // release is its own entry point rather than the owned-text release.
  if (callee == "string.builder") return "string.builder_free";""",
))

checker_edits.append((
    """  if (callee == "string.concat" || callee == "string.slice" ||
      callee == "string.from_int" || callee == "string.from_float")
    return "file.free_text";""",
    """  if (callee == "string.concat" || callee == "string.slice" ||
      callee == "string.from_int" || callee == "string.from_float" ||
      callee == "string.trim" || callee == "string.builder_build" ||
      callee == "input")
    return "file.free_text";""",
))

# 3. `input` allocates a buffer per line, so the language owns what it reads.
checker_edits.append((
    """    return Type::string_type();
  }

  // Builtin 'length'""",
    """    return Type::owned_string_type();
  }

  // Builtin 'length'""",
))

# 4. String search, trim, builder, and the environment lookup.
checker_edits.append((
    """  // The process arguments, as a view over the table the runtime built at startup.""",
    """  // Text search. `find` answers a byte index and -1 for "absent"; `contains` is
  // the same walk answered as a bool, so the two always agree, including about
  // the empty needle, which is found at byte 0 of every string.
  if (call.callee() == "string.contains" || call.callee() == "string.find") {
    const Type answer = call.callee() == "string.contains" ? Type::bool_type()
                                                           : Type::int_type();
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() +
                             "' takes the text and the text to search for, but " +
                             to_string(call.arguments().size()) + " were given");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return answer;
    }
    const Type text_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Type needle_type = check_expression(const_cast<Expr&>(*call.arguments()[1]));
    if (text_type.is_valid() && !text_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'" + call.callee() + "' requires a string to search, not '" +
                             text_type.to_string() + "'");
    if (needle_type.is_valid() && !needle_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'" + call.callee() + "' requires a string to search for, not '" +
                             needle_type.to_string() + "'");
    return answer;
  }
  if (call.callee() == "string.trim") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'string.trim' takes exactly one string, but " +
                             to_string(call.arguments().size()) + " were given");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::owned_string_type();
    }
    const Type text_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (text_type.is_valid() && !text_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'string.trim' requires a string, not '" +
                             text_type.to_string() + "'");
    return Type::owned_string_type();
  }

  // A text builder is an opaque runtime handle the language holds as `byte*`,
  // the same representation `mutex.create` uses, so it needs no new type kind.
  // Appending grows the buffer geometrically and the final build copies once,
  // which is what keeps a loop that assembles a long string linear instead of
  // quadratic in the number of pieces.
  if (call.callee() == "string.builder") {
    if (!call.arguments().empty()) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'string.builder' takes no arguments, but " +
                             to_string(call.arguments().size()) + " were given");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
    }
    return Type::pointer_type(Type::byte_type());
  }
  if (call.callee() == "string.builder_append") {
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'string.builder_append' takes a builder and the text to append");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::void_type();
    }
    const Type handle_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Type piece_type = check_expression(const_cast<Expr&>(*call.arguments()[1]));
    if (handle_type.is_valid() && !handle_type.is_pointer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'string.builder_append' requires a builder handle, not '" +
                             handle_type.to_string() + "'");
    if (piece_type.is_valid() && !piece_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'string.builder_append' requires a string to append, not '" +
                             piece_type.to_string() + "'");
    return Type::void_type();
  }
  if (call.callee() == "string.builder_build" || call.callee() == "string.builder_free") {
    const Type answer = call.callee() == "string.builder_build"
                            ? Type::owned_string_type()
                            : Type::void_type();
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes exactly one builder handle");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return answer;
    }
    const Type handle_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (handle_type.is_valid() && !handle_type.is_pointer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'" + call.callee() + "' requires a builder handle, not '" +
                             handle_type.to_string() + "'");
    return answer;
  }

  // An environment variable. The CRT owns the bytes and keeps them for the life
  // of the process, so the answer is borrowed: nothing in the language releases
  // it and a value read here stays valid wherever it is passed.
  if (call.callee() == "env.get") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'env.get' takes exactly one variable name, but " +
                             to_string(call.arguments().size()) + " were given");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::string_type();
    }
    const Type name_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (name_type.is_valid() && !name_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'env.get' requires the variable name as a string, not '" +
                             name_type.to_string() + "'");
    return Type::string_type();
  }

  // The process arguments, as a view over the table the runtime built at startup.""",
))

# 5. Math breadth: round, pow, min, max.
checker_edits.append((
    """  // Math builtins: sqrt, sin, cos, abs, floor, ceil (and math.<name>)
  string fn_name = call.callee();
  if (fn_name.rfind("math.", 0) == 0) fn_name = fn_name.substr(5);
  // A declaration of the same name is the stronger answer. `extern int function
  // abs(int)` names a C symbol, and a program that wrote it means that one - the
  // builtin spelling is `math.abs`. Without this the declaration was unreachable:
  // the bare name matched the builtin first and the call was typed as the
  // builtin's f64 while the declared ABI stayed integer.
  const bool shadowed_by_declaration = find_function(call.callee()) != nullptr;
  if (!shadowed_by_declaration &&
      (fn_name == "sqrt" || fn_name == "sin" || fn_name == "cos" ||
       fn_name == "abs" || fn_name == "floor" || fn_name == "ceil")) {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "math function '" + call.callee() + "' takes exactly one argument, but " +
                             to_string(call.arguments().size()) + " were given");
      return Type::f64_type();
    }
    const Type arg_type = check_expression(const_cast<Expr&>(*call.arguments().front()));
    if (arg_type.is_valid() && !arg_type.is_numeric()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments().front()->location(),
                         "math function '" + call.callee() + "' requires a numeric argument, not '" +
                             arg_type.to_string() + "'");
    }
    // Integer absolute value is exact and needs no float round trip, so `abs`
    // keeps its argument's integer type. The transcendental and rounding
    // functions are float operations by definition and stay f64.
    if (fn_name == "abs" && arg_type.is_valid() && arg_type.is_integer())
      return arg_type;
    return Type::f64_type();
  }""",
    """  // Math builtins: sqrt, sin, cos, abs, floor, ceil, round, pow, min, max
  // (and math.<name>)
  string fn_name = call.callee();
  if (fn_name.rfind("math.", 0) == 0) fn_name = fn_name.substr(5);
  // A declaration of the same name is the stronger answer. `extern int function
  // abs(int)` names a C symbol, and a program that wrote it means that one - the
  // builtin spelling is `math.abs`. Without this the declaration was unreachable:
  // the bare name matched the builtin first and the call was typed as the
  // builtin's f64 while the declared ABI stayed integer.
  const bool shadowed_by_declaration = find_function(call.callee()) != nullptr;
  const bool two_operand_math =
      fn_name == "pow" || fn_name == "min" || fn_name == "max";
  if (!shadowed_by_declaration &&
      (fn_name == "sqrt" || fn_name == "sin" || fn_name == "cos" ||
       fn_name == "abs" || fn_name == "floor" || fn_name == "ceil" ||
       fn_name == "round" || two_operand_math)) {
    const size_t arity = two_operand_math ? 2 : 1;
    if (call.arguments().size() != arity) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "math function '" + call.callee() + "' takes exactly " +
                             to_string(arity) +
                             (arity == 1 ? " argument, but " : " arguments, but ") +
                             to_string(call.arguments().size()) + " were given");
      return Type::f64_type();
    }
    Type first_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (first_type.is_valid() && !first_type.is_numeric()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "math function '" + call.callee() + "' requires a numeric argument, not '" +
                             first_type.to_string() + "'");
    }
    Type second_type = first_type;
    if (arity == 2) {
      second_type = check_expression(const_cast<Expr&>(*call.arguments()[1]));
      if (second_type.is_valid() && !second_type.is_numeric()) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                           "math function '" + call.callee() +
                               "' requires a numeric argument, not '" +
                               second_type.to_string() + "'");
      }
    }
    // Integer absolute value is exact and needs no float round trip, so `abs`
    // keeps its argument's integer type. `min`/`max` do the same when both
    // operands share one integer type, which is what makes them usable on
    // counters and sizes; every other case is a float operation.
    const bool keeps_integer = fn_name == "abs" || fn_name == "min" || fn_name == "max";
    if (keeps_integer && first_type.is_valid() && first_type.is_integer() &&
        (arity == 1 || (second_type.is_valid() && second_type.is_integer() &&
                        second_type.to_string() == first_type.to_string())))
      return first_type;
    return Type::f64_type();
  }""",
))

# ---------------------------------------------------------------- TirToMlir
lowering_edits = []

# 1. New runtime symbols, next to the other string and math entries.
lowering_edits.append((
    """        } else if (callee == "memory.array_live_count") {""",
    """        } else if (callee == "string.contains") {
          runtime_sym = "nrq_string_contains";
          runtime_ret_ty = builder_.getI32Type();
          runtime_arg_tys = {llvm_ptr_type(ctx_), llvm_ptr_type(ctx_)};
        } else if (callee == "string.find") {
          runtime_sym = "nrq_string_find";
          runtime_ret_ty = builder_.getI64Type();
          runtime_arg_tys = {llvm_ptr_type(ctx_), llvm_ptr_type(ctx_)};
        } else if (callee == "string.trim") {
          runtime_sym = "nrq_string_trim";
          runtime_ret_ty = llvm_ptr_type(ctx_);
          runtime_arg_tys = {llvm_ptr_type(ctx_)};
        } else if (callee == "string.builder") {
          runtime_sym = "nrq_string_builder_new";
          runtime_ret_ty = llvm_ptr_type(ctx_);
          runtime_arg_tys = {};
        } else if (callee == "string.builder_append") {
          runtime_sym = "nrq_string_builder_append";
          runtime_ret_ty = mlir::LLVM::LLVMVoidType::get(ctx_);
          runtime_arg_tys = {llvm_ptr_type(ctx_), llvm_ptr_type(ctx_)};
        } else if (callee == "string.builder_build") {
          runtime_sym = "nrq_string_builder_build";
          runtime_ret_ty = llvm_ptr_type(ctx_);
          runtime_arg_tys = {llvm_ptr_type(ctx_)};
        } else if (callee == "string.builder_free") {
          runtime_sym = "nrq_string_builder_free";
          runtime_ret_ty = mlir::LLVM::LLVMVoidType::get(ctx_);
          runtime_arg_tys = {llvm_ptr_type(ctx_)};
        } else if (callee == "env.get") {
          runtime_sym = "nrq_env_get";
          runtime_ret_ty = llvm_ptr_type(ctx_);
          runtime_arg_tys = {llvm_ptr_type(ctx_)};
        } else if (callee == "input") {
          runtime_sym = "nrq_input_line";
          runtime_ret_ty = llvm_ptr_type(ctx_);
          runtime_arg_tys = {llvm_ptr_type(ctx_)};
        } else if (callee == "memory.array_live_count") {""",
))

# 2. `input()` may be written without a prompt; the entry point still takes the
#    pointer, so the absent prompt is passed as null rather than as no argument.
lowering_edits.append((
    """        if (!runtime_sym.empty()) {
          auto fn = ensure_runtime_fn(""",
    """        // An absent prompt is still one ABI argument: the runtime reads a null
        // prompt as "print nothing" rather than as a different signature.
        if (callee == "input" && args.empty()) {
          args.push_back(builder_
                             .create<mlir::LLVM::ZeroOp>(loc, llvm_ptr_type(ctx_))
                             .getResult());
        }

        if (!runtime_sym.empty()) {
          auto fn = ensure_runtime_fn(""",
))

# 3. Math breadth: pow and round are float operations; min/max keep an integer
#    result exact by lowering to a compare and a select on the operands.
lowering_edits.append((
    """        } else if (callee == "math.ceil" || callee == "ceil") {
          runtime_sym = "nrq_ceil";
          runtime_ret_ty = builder_.getF64Type();
          runtime_arg_tys = {builder_.getF64Type()};
        }""",
    """        } else if (callee == "math.ceil" || callee == "ceil") {
          runtime_sym = "nrq_ceil";
          runtime_ret_ty = builder_.getF64Type();
          runtime_arg_tys = {builder_.getF64Type()};
        } else if (callee == "math.round" || callee == "round") {
          runtime_sym = "nrq_round";
          runtime_ret_ty = builder_.getF64Type();
          runtime_arg_tys = {builder_.getF64Type()};
        } else if (callee == "math.pow" || callee == "pow") {
          runtime_sym = "nrq_pow_f64";
          runtime_ret_ty = builder_.getF64Type();
          runtime_arg_tys = {builder_.getF64Type(), builder_.getF64Type()};
        } else if (callee == "math.min" || callee == "min" ||
                   callee == "math.max" || callee == "max") {
          // Two integers of one type need no float round trip: the comparison is
          // exact and the select is one instruction, so the answer keeps the
          // operand type the checker gave it.
          const bool wants_minimum = callee == "math.min" || callee == "min";
          if (op.result.is_valid() && op.result.type.is_integer() &&
              args.size() == 2 &&
              mlir::isa<mlir::IntegerType>(args[0].getType()) &&
              args[0].getType() == args[1].getType()) {
            const auto predicate = wants_minimum ? mlir::LLVM::ICmpPredicate::slt
                                                 : mlir::LLVM::ICmpPredicate::sgt;
            mlir::Value chosen = builder_
                                     .create<mlir::LLVM::ICmpOp>(loc, predicate, args[0],
                                                                 args[1])
                                     .getResult();
            set(op.result,
                builder_.create<mlir::LLVM::SelectOp>(loc, chosen, args[0], args[1])
                    .getResult());
            return true;
          }
          runtime_sym = wants_minimum ? "nrq_min" : "nrq_max";
          runtime_ret_ty = builder_.getF64Type();
          runtime_arg_tys = {builder_.getF64Type(), builder_.getF64Type()};
        }""",
))

# 4. The new entry points neither allocate a managed object nor collect.
lowering_edits.append((
    """      "nrq_print_cstr", "nrq_strlen", "nrq_args_length", "nrq_args_get",
      "math.sqrt", "sqrt", "math.sin", "sin", "math.cos", "cos",
      "math.abs", "abs", "math.floor", "floor", "math.ceil", "ceil",""",
    """      "nrq_print_cstr", "nrq_strlen", "nrq_args_length", "nrq_args_get",
      "string.contains", "string.find", "string.trim", "string.builder",
      "string.builder_append", "string.builder_build", "string.builder_free",
      "env.get", "input",
      "math.sqrt", "sqrt", "math.sin", "sin", "math.cos", "cos",
      "math.abs", "abs", "math.floor", "floor", "math.ceil", "ceil",
      "math.round", "round", "math.pow", "pow", "math.min", "min",
      "math.max", "max",""",
))

patch(TYPE_CHECKER, checker_edits)
patch(TIR_TO_MLIR, lowering_edits)
