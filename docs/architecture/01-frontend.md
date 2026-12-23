# 01 — Frontend Architecture

## 1. Source Mapping

`SourceFile` owns the source buffer text and builds a 0-based offset to 1-based line/column index upon construction.
Columns count UTF-8 bytes in Phase 1 (full Unicode grapheme cluster counting is planned for Phase 4). Every token, AST node, and diagnostic holds an immutable `SourceLocation` span (`file`, `offset`, `line`, `column`, `length`).

## 2. Lexer Design

The lexer uses maximal munch over `std::string_view`.
- String literals decode escape sequences (`\n`, `\t`, `\r`, `\\`, `\"`, `\0`), storing both raw source text and unescaped value.
- Decimal integer literals are validated against 64-bit integer limits (`int` is fixed `i64`).
- All Phase 2 operators (`+`, `-`, `*`, `/`, `%`, `**`, `==`, `!=`, `<`, `<=`, `>`, `>=`, `&&`, `||`, `!`, `&`, `|`, `^`, `~`, `<<`, `>>`, `=`, `+=`, `-=`, etc.) and keywords (`if`, `else`, `while`, `for`, `break`, `continue`, `struct`, `module`, `import`, `async`, `await`, etc.) are recognized at the lexer level to avoid lexer churn in future phases.

## 3. Parser & AST

The parser is a hand-written recursive-descent parser.
- Constructs strongly typed AST node classes with tag discriminators.
- Recovers from syntax errors by synchronizing to statement boundaries (semicolons, closing braces, declaration keywords) rather than crashing or terminating early.
- Explicitly rejects Phase 2 operators and reserved keywords with diagnostic code `NRQ2100`, naming the phase in which they are scheduled.

## 4. Speculative Parsing and Backtracking (`1.098-psi`)

Match-statement, match-arm and switch-arm labels are parsed speculatively: the
parser first attempts `parse_pattern()`, and when that fails it rewinds and
parses a constant expression label instead (for example `(-TWO) => ...` or
`case (-TWO):`). Before `1.098-psi` these fallback sites restored only
`position_`. A failed pattern attempt that consumed an opener such as `(` left
`delimiter_depth_` incremented, so later delimiters were misread; the abandoned
attempt also leaked speculative diagnostics and could leave a `>>` token split
in place.

A shared `SpeculativeCheckpoint` now saves `position_`, `delimiter_depth_`,
`parse_depth_reported_` and the `>>` split state; diagnostics and token-split
mutations are buffered while speculative parsing is active and are committed or
discarded together with the attempt. All three fallback sites route through
`parse_pattern_or_expression_label()`, including colon reservation for switch
arms, so a failed pattern attempt cannot alter delimiter accounting or emit
spurious tuple-pattern diagnostics (`NRQ2002`). The conditional fixture
`parser_label_backtrack_conditional` and the negative recovery fixtures
`parser_label_backtrack_match_recovery` and
`parser_label_backtrack_switch_recovery` cover the expression-label fallback
and malformed-source recovery.
