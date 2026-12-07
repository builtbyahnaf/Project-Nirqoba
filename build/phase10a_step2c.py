#!/usr/bin/env python3
"""Phase 10a Step 2c: report declaration gaps on every Sema path and print the
new declarations in the AST dump.

The driver checks through `check_modules`, which never calls `check(Program&)`, so
the gap diagnostics added for the single-program path were invisible to a real
compile: the enum or class parsed cleanly and then vanished from the program. One
helper now serves both entry points.
"""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def patch(relative_path, replacements):
    path = ROOT / relative_path
    text = path.read_text(encoding="utf-8")
    crlf = "\r\n" in text
    work = text.replace("\r\n", "\n")
    for old, new in replacements:
        count = work.count(old)
        if count != 1:
            sys.exit(f"{relative_path}: anchor found {count}x\n{old[:160]}")
        work = work.replace(old, new)
    if crlf:
        work = work.replace("\n", "\r\n")
    path.write_text(work, encoding="utf-8", newline="")
    print(f"patched {relative_path}")


patch("compiler/include/nirqoba/Sema/TypeChecker.h", [(
    """  bool check_modules(const std::vector<std::unique_ptr<ModuleUnit>>& modules);""",
    """  bool check_modules(const std::vector<std::unique_ptr<ModuleUnit>>& modules);
  // Reports the Phase 10 structural primitives the parser accepts but Sema and
  // lowering do not implement yet. Both entry points call it, so a declaration is
  // never silently dropped by the one that is not in use.
  void report_unimplemented_declarations(const Program& program);""",
)])

patch("compiler/lib/Sema/TypeChecker.cpp", [
    (
        """  // Phase 10a parses the structural primitives and refuses them here until
  // Phase 10b gives them types and lowering. Reporting at the declaration means a
  // program that uses one is told it is a gap, instead of the declaration being
  // silently ignored and the program typed as if it had never been written.
  for (const auto& decl : program.enums())
    diagnostics_.error(diag::kNotImplementedYet, decl->location(),
                       "enum '" + decl->name() +
                           "' is parsed but not implemented yet (Phase 10b)");
  for (const auto& decl : program.classes())
    diagnostics_.error(diag::kNotImplementedYet, decl->location(),
                       "class '" + decl->name() +
                           "' is parsed but not implemented yet (Phase 10b)");
  for (const auto& decl : program.traits())
    diagnostics_.error(diag::kNotImplementedYet, decl->location(),
                       "trait '" + decl->name() +
                           "' is parsed but not implemented yet (Phase 10b)");
  for (const auto& decl : program.interfaces())
    diagnostics_.error(diag::kNotImplementedYet, decl->location(),
                       "interface '" + decl->name() +
                           "' is parsed but not implemented yet (Phase 10b)");

  // Pass 1""",
        """  report_unimplemented_declarations(program);

  // Pass 1""",
    ),
    (
        """bool TypeChecker::check(Program& program) {""",
        """// Phase 10a parses the structural primitives and refuses them here until Phase
// 10b gives them types and lowering. Reporting at the declaration means a program
// that uses one is told it is a gap, instead of the declaration being silently
// ignored and the program typed as if it had never been written.
void TypeChecker::report_unimplemented_declarations(const Program& program) {
  for (const auto& decl : program.enums())
    diagnostics_.error(diag::kNotImplementedYet, decl->location(),
                       "enum '" + decl->name() +
                           "' is parsed but not implemented yet (Phase 10b)");
  for (const auto& decl : program.classes())
    diagnostics_.error(diag::kNotImplementedYet, decl->location(),
                       "class '" + decl->name() +
                           "' is parsed but not implemented yet (Phase 10b)");
  for (const auto& decl : program.traits())
    diagnostics_.error(diag::kNotImplementedYet, decl->location(),
                       "trait '" + decl->name() +
                           "' is parsed but not implemented yet (Phase 10b)");
  for (const auto& decl : program.interfaces())
    diagnostics_.error(diag::kNotImplementedYet, decl->location(),
                       "interface '" + decl->name() +
                           "' is parsed but not implemented yet (Phase 10b)");
}

bool TypeChecker::check(Program& program) {""",
    ),
    (
        """  // Pass 0: register every struct under its module-qualified name. The entry""",
        """  // The driver checks through this entry point, not through check(Program&), so
  // the declaration gaps are reported per module here.
  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    report_unimplemented_declarations(*unit->ast);
  }

  // Pass 0: register every struct under its module-qualified name. The entry""",
    ),
])

patch("compiler/lib/Frontend/AstPrinter.cpp", [
    (
        """    for (const auto& function : program.functions()) {
      print_function(*function);
    }
    return out_.str();""",
        """    for (const auto& decl : program.enums()) {
      print_enum(*decl);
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
    return out_.str();""",
    ),
    (
        """  void print_struct(const StructDecl& str) {""",
        """  void print_enum(const EnumDecl& decl) {
    indent();
    out_ << visibility_spelling(decl.visibility()) << " enum @" << decl.name() << " ("
         << decl.location().line << ":" << decl.location().column << ")\\n";
    ++depth_;
    for (const Enumerator& value : decl.enumerators()) {
      indent();
      out_ << value.name;
      if (value.value) out_ << " = " << expression(*value.value);
      out_ << "\\n";
    }
    --depth_;
  }

  void print_class(const ClassDecl& decl) {
    indent();
    out_ << visibility_spelling(decl.visibility()) << " class @" << decl.name() << " ("
         << decl.location().line << ":" << decl.location().column << ")\\n";
    ++depth_;
    for (const Parameter& field : decl.fields()) {
      indent();
      out_ << field.type.to_string() << " @" << field.name << "\\n";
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
         << location.line << ":" << location.column << ")\\n";
    ++depth_;
    for (const auto& method : methods) {
      indent();
      out_ << "signature @" << method->name() << " : "
           << method->return_type().to_string() << "\\n";
    }
    --depth_;
  }

  void print_struct(const StructDecl& str) {""",
    ),
])
