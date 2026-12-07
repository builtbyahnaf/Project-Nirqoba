#!/usr/bin/env python3
"""Micro-Phase 10b part 4: checker catalogs."""

import re
import sys
from pathlib import Path

path = Path(__file__).resolve().parent.parent / "compiler/include/nirqoba/Sema/TypeChecker.h"
text = path.read_text(encoding="utf-8")
crlf = "\r\n" in text
work = text.replace("\r\n", "\n")

match = re.search(r"^( *std::unordered_map<std::string, StructInfo> structs_;)$", work, re.M)
if match is None:
    sys.exit("no structs_ catalog member found")
if "enums_;" in work:
    print("catalogs already declared")
else:
    insertion = (
        match.group(1)
        + "\n  // Enum and class catalogs, both keyed by the name a declaration introduced.\n"
        "  std::unordered_map<std::string, EnumInfo> enums_;\n"
        "  std::unordered_map<std::string, ClassInfo> classes_;"
    )
    work = work.replace(match.group(1), insertion, 1)
    path.write_text(work.replace("\n", "\r\n") if crlf else work, encoding="utf-8", newline="")
    print("declared enum and class catalogs")
