import pathlib

CR = chr(13)
LF = chr(10)


def read(path):
    with open(path, "r", newline="", encoding="utf-8") as handle:
        return handle.read().replace(CR + LF, LF)


def write(path, text):
    with open(path, "w", newline="", encoding="utf-8") as handle:
        handle.write(text)


def replace_once(path, old, new):
    text = read(path)
    if old not in text:
        raise SystemExit("missing marker in " + path + ": " + old[:60])
    write(path, text.replace(old, new, 1))


sema_strings = r"""  // Case folding, affixes and replacement return owned buffers; the splitter
  // answers how many parts the text has and produces each part as a copy; code
  // point iteration decodes the UTF-8 scalar values.
  if (call.callee() == "string.lower" || call.callee() == "string.upper" ||
      call.callee() == "string.replace") {
    const bool is_replace = call.callee() == "string.replace";
    const size_t expected = is_replace ? 3 : 1;
    if (call.arguments().size() != expected) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes " +
                             to_string(expected) + " string argument" +
                             (expected == 1 ? "" : "s") + ", but " +
                             to_string(call.arguments().size()) + " were given");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::owned_string_type();
    }
    for (const ExprPtr& argument : call.arguments()) {
      const Type type = check_expression(const_cast<Expr&>(*argument));
      if (type.is_valid() && !type.is_string())
        diagnostics_.error(diag::kTypeMismatch, argument->location(),
                           "'" + call.callee() + "' requires a string, not '" +
                               type.to_string() + "'");
    }
    return Type::owned_string_type();
  }
  if (call.callee() == "string.starts_with" ||
      call.callee() == "string.ends_with") {
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes the text and the affix, but " +
                             to_string(call.arguments().size()) + " were given");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::bool_type();
    }
    for (const ExprPtr& argument : call.arguments()) {
      const Type type = check_expression(const_cast<Expr&>(*argument));
      if (type.is_valid() && !type.is_string())
        diagnostics_.error(diag::kTypeMismatch, argument->location(),
                           "'" + call.callee() + "' requires a string, not '" +
                               type.to_string() + "'");
    }
    return Type::bool_type();
  }
  if (call.callee() == "string.split_count") {
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'string.split_count' takes the text and the delimiter");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::int_type();
    }
    for (const ExprPtr& argument : call.arguments()) {
      const Type type = check_expression(const_cast<Expr&>(*argument));
      if (type.is_valid() && !type.is_string())
        diagnostics_.error(diag::kTypeMismatch, argument->location(),
                           "'string.split_count' requires a string, not '" +
                               type.to_string() + "'");
    }
    return Type::int_type();
  }
  if (call.callee() == "string.split_at") {
    if (call.arguments().size() != 3) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'string.split_at' takes the text, the delimiter and the "
                         "part index");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::owned_string_type();
    }
    const Type text_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Type delimiter_type = check_expression(const_cast<Expr&>(*call.arguments()[1]));
    const Type index_type = check_expression(const_cast<Expr&>(*call.arguments()[2]));
    if (text_type.is_valid() && !text_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'string.split_at' requires a string, not '" +
                             text_type.to_string() + "'");
    if (delimiter_type.is_valid() && !delimiter_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'string.split_at' delimiter must be a string");
    if (index_type.is_valid() && !index_type.is_integer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[2]->location(),
                         "'string.split_at' part index must be an integer");
    return Type::owned_string_type();
  }
  if (call.callee() == "string.code_point_count") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'string.code_point_count' takes exactly one string");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::int_type();
    }
    const Type text_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (text_type.is_valid() && !text_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'string.code_point_count' requires a string, not '" +
                             text_type.to_string() + "'");
    return Type::int_type();
  }
  if (call.callee() == "string.code_point_at") {
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'string.code_point_at' takes the text and the code point "
                         "index");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::int_type();
    }
    const Type text_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Type index_type = check_expression(const_cast<Expr&>(*call.arguments()[1]));
    if (text_type.is_valid() && !text_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'string.code_point_at' requires a string, not '" +
                             text_type.to_string() + "'");
    if (index_type.is_valid() && !index_type.is_integer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'string.code_point_at' index must be an integer");
    return Type::int_type();
  }

"""

sema_files = r"""  // The fallible file operations answer with a Win32 error code and let the
  // standard module wrap each one in a `Result`. No failure panics here.
  if (call.callee() == "file.last_error") {
    if (!call.arguments().empty())
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'file.last_error' takes no arguments, but " +
                             to_string(call.arguments().size()) + " were given");
    for (const ExprPtr& argument : call.arguments())
      check_expression(const_cast<Expr&>(*argument));
    return Type::int_type();
  }
  if (call.callee() == "file.remove" || call.callee() == "file.mkdir") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' expects 1 argument (path: string)");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::int_type();
    }
    const Type path_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (path_type.is_valid() && !path_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'" + call.callee() + "' path must be a 'string', not '" +
                             path_type.to_string() + "'");
    return Type::int_type();
  }
  if (call.callee() == "file.rename") {
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'file.rename' expects 2 arguments (from: string, to: string)");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::int_type();
    }
    for (const ExprPtr& argument : call.arguments()) {
      const Type type = check_expression(const_cast<Expr&>(*argument));
      if (type.is_valid() && !type.is_string())
        diagnostics_.error(diag::kTypeMismatch, argument->location(),
                           "'file.rename' paths must be 'string', not '" +
                               type.to_string() + "'");
    }
    return Type::int_type();
  }
  if (call.callee() == "file.list_count") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'file.list_count' expects 1 argument (path: string)");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::int_type();
    }
    const Type path_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (path_type.is_valid() && !path_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'file.list_count' path must be a 'string', not '" +
                             path_type.to_string() + "'");
    return Type::int_type();
  }
  if (call.callee() == "file.list_name") {
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'file.list_name' expects 2 arguments (path: string, index: int)");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::owned_string_type();
    }
    const Type path_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Type index_type = check_expression(const_cast<Expr&>(*call.arguments()[1]));
    if (path_type.is_valid() && !path_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'file.list_name' path must be a 'string', not '" +
                             path_type.to_string() + "'");
    if (index_type.is_valid() && !index_type.is_integer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'file.list_name' index must be an integer");
    return Type::owned_string_type();
  }
  if (call.callee() == "file.size" || call.callee() == "file.modified_time") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' expects 1 argument (path: string)");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::int_type();
    }
    const Type path_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (path_type.is_valid() && !path_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'" + call.callee() + "' path must be a 'string', not '" +
                             path_type.to_string() + "'");
    return Type::int_type();
  }

"""

replace_once("compiler/lib/Sema/TypeChecker.cpp",
              "  if (call.callee() == \"string.trim\") {", sema_strings +
              "  if (call.callee() == \"string.trim\") {")
replace_once("compiler/lib/Sema/TypeChecker.cpp",
              "  // File I/O builtins: file.read_text, file.write_text, file.append_text, file.exists\n",
              sema_files +
              "  // File I/O builtins: file.read_text, file.write_text, file.append_text, file.exists\n")

lower_strings = r"""        } else if (callee == "string.lower") {
          runtime_sym = "nrq_string_to_lower";
          runtime_ret_ty = llvm_ptr_type(ctx_);
          runtime_arg_tys = {llvm_ptr_type(ctx_)};
        } else if (callee == "string.upper") {
          runtime_sym = "nrq_string_to_upper";
          runtime_ret_ty = llvm_ptr_type(ctx_);
          runtime_arg_tys = {llvm_ptr_type(ctx_)};
        } else if (callee == "string.starts_with") {
          runtime_sym = "nrq_string_starts_with";
          runtime_ret_ty = builder_.getI32Type();
          runtime_arg_tys = {llvm_ptr_type(ctx_), llvm_ptr_type(ctx_)};
        } else if (callee == "string.ends_with") {
          runtime_sym = "nrq_string_ends_with";
          runtime_ret_ty = builder_.getI32Type();
          runtime_arg_tys = {llvm_ptr_type(ctx_), llvm_ptr_type(ctx_)};
        } else if (callee == "string.replace") {
          runtime_sym = "nrq_string_replace";
          runtime_ret_ty = llvm_ptr_type(ctx_);
          runtime_arg_tys = {llvm_ptr_type(ctx_), llvm_ptr_type(ctx_),
                              llvm_ptr_type(ctx_)};
        } else if (callee == "string.split_count") {
          runtime_sym = "nrq_string_split_count";
          runtime_ret_ty = builder_.getI64Type();
          runtime_arg_tys = {llvm_ptr_type(ctx_), llvm_ptr_type(ctx_)};
        } else if (callee == "string.split_at") {
          runtime_sym = "nrq_string_split_at";
          runtime_ret_ty = llvm_ptr_type(ctx_);
          runtime_arg_tys = {llvm_ptr_type(ctx_), llvm_ptr_type(ctx_),
                              builder_.getI64Type()};
        } else if (callee == "string.code_point_count") {
          runtime_sym = "nrq_string_code_point_count";
          runtime_ret_ty = builder_.getI64Type();
          runtime_arg_tys = {llvm_ptr_type(ctx_)};
        } else if (callee == "string.code_point_at") {
          runtime_sym = "nrq_string_code_point_at";
          runtime_ret_ty = builder_.getI32Type();
          runtime_arg_tys = {llvm_ptr_type(ctx_), builder_.getI64Type()};
"""

lower_files = r"""        } else if (callee == "file.last_error") {
          runtime_sym = "nrq_file_last_error";
          runtime_ret_ty = builder_.getI32Type();
          runtime_arg_tys = {};
        } else if (callee == "file.remove" || callee == "file.mkdir") {
          runtime_sym = callee == "file.remove" ? "nrq_file_remove"
                                                : "nrq_file_mkdir";
          runtime_ret_ty = builder_.getI32Type();
          runtime_arg_tys = {llvm_ptr_type(ctx_)};
        } else if (callee == "file.rename") {
          runtime_sym = "nrq_file_rename";
          runtime_ret_ty = builder_.getI32Type();
          runtime_arg_tys = {llvm_ptr_type(ctx_), llvm_ptr_type(ctx_)};
        } else if (callee == "file.list_count") {
          runtime_sym = "nrq_file_list_count";
          runtime_ret_ty = builder_.getI32Type();
          runtime_arg_tys = {llvm_ptr_type(ctx_)};
        } else if (callee == "file.list_name") {
          runtime_sym = "nrq_file_list_name";
          runtime_ret_ty = llvm_ptr_type(ctx_);
          runtime_arg_tys = {llvm_ptr_type(ctx_), builder_.getI64Type()};
        } else if (callee == "file.size") {
          runtime_sym = "nrq_file_size";
          runtime_ret_ty = builder_.getI64Type();
          runtime_arg_tys = {llvm_ptr_type(ctx_)};
        } else if (callee == "file.modified_time") {
          runtime_sym = "nrq_file_modified_time";
          runtime_ret_ty = builder_.getI64Type();
          runtime_arg_tys = {llvm_ptr_type(ctx_)};
"""

replace_once("compiler/lib/Lowering/TirToMlir.cpp",
              "        } else if (callee == \"string.concat\") {",
              lower_strings + "        } else if (callee == \"string.concat\") {")
replace_once("compiler/lib/Lowering/TirToMlir.cpp",
              "        } else if (callee == \"file.open\") {",
              lower_files + "        } else if (callee == \"file.open\") {")

replace_once("compiler/lib/Lowering/TirToMlir.cpp",
              "      \"file.exists\",     \"file.close\",       \"file.read_text_owned\",\n",
              "      \"file.exists\",     \"file.close\",       \"file.read_text_owned\",\n"
              "      \"file.remove\",     \"file.rename\",      \"file.mkdir\",\n"
              "      \"file.list_count\", \"file.list_name\",   \"file.size\",\n"
              "      \"file.modified_time\", \"file.last_error\",\n"
              "      \"string.lower\",    \"string.upper\",     \"string.starts_with\",\n"
              "      \"string.ends_with\", \"string.replace\",   \"string.split_count\",\n"
              "      \"string.split_at\", \"string.code_point_count\",\n"
              "      \"string.code_point_at\",\n")

replace_once("compiler/lib/Lowering/TirToMlir.cpp",
              "      \"env.args\", \"string.concat\", \"string.equals\", \"string.slice\",\n",
              "      \"env.args\", \"string.concat\", \"string.equals\", \"string.slice\",\n"
              "      \"string.lower\", \"string.upper\", \"string.starts_with\",\n"
              "      \"string.ends_with\", \"string.replace\", \"string.split_count\",\n"
              "      \"string.split_at\", \"string.code_point_count\",\n"
              "      \"string.code_point_at\",\n")
replace_once("compiler/lib/Lowering/TirToMlir.cpp",
              "      \"file.exists\", \"socket.connect\", \"socket.close\", \"socket.send\",\n",
              "      \"file.exists\", \"file.remove\", \"file.rename\", \"file.mkdir\",\n"
              "      \"file.list_count\", \"file.list_name\", \"file.size\",\n"
              "      \"file.modified_time\", \"file.last_error\",\n"
              "      \"socket.connect\", \"socket.close\", \"socket.send\",\n")

print("compiler patched")
