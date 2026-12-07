"""Fix-ups: the anonymous namespace holding the transform needs its own closer,
and the helper that builds the machine-settling statement returns a statement."""

import sys


def patch(path, edits):
    with open(path, "r", encoding="utf-8", newline="") as handle:
        text = handle.read()
    crlf = "\r\n" in text
    text = text.replace("\r\n", "\n")
    for old, new in edits:
        count = text.count(old)
        if count != 1:
            sys.exit(f"{path}: anchor found {count} times:\n{old[:200]}")
        text = text.replace(old, new)
    if crlf:
        text = text.replace("\n", "\r\n")
    with open(path, "w", encoding="utf-8", newline="") as handle:
        handle.write(text)
    print(f"patched {path} ({len(edits)} edits)")


patch("compiler/lib/Frontend/Parser.cpp", [
    (
        """    program.methods().push_back(Program::MethodLink{decl.name(), method_name, flattened});
  }
}

namespace {""",
        """    program.methods().push_back(Program::MethodLink{decl.name(), method_name, flattened});
  }
}
}  // namespace

namespace {""",
    ),
    (
        """ExprPtr async_finish_machine(const SourceLocation& location) {""",
        """StmtPtr async_finish_machine(const SourceLocation& location) {""",
    ),
])
