# Phase 0.963-beta — Custom Bit-Width Numerics, Quantization and `register`

Release label `0.961-beta` -> `0.963-beta`.

## What was delivered

| # | Item | Where |
|---|------|-------|
| 1 | Canonical spellings: `int8..int64`, `uint`, `uint8..uint64`, `float`, `double`, `float16` | `Frontend/Token.h`, `Token.cpp` |
| 2 | Sub-byte and odd widths: `int4`, `uint4`, `int12`, `uint12`, `int24`, `uint24` | `Common/Type.h` |
| 3 | 1.58-bit ternary `t1` and the quantized floats `float4/8/12/24`, `ufloat4/8/12/16/24` | `Common/Type.h` |
| 4 | Canonical printing, mangling and parsing of every spelling | `Common/Type.cpp` |
| 5 | Literal suffixes for every spelling, longest match first | `Frontend/Lexer.cpp` |
| 6 | Parser accepts every type keyword and `register` declarations | `Frontend/Parser.cpp`, `Frontend/Ast.h` |
| 7 | `register` Sema rules: no address, no escaping capture, scalar only | `Sema/TypeChecker.cpp`, `Sema/SymbolTable.h` |
| 8 | Layout: whole-byte size and alignment of every width | `Lowering/DataLayout.cpp` |
| 9 | LLVM mapping: arbitrary integer widths, `half`, quantized floats as bit patterns | `Lowering/TirToMlir.cpp` |
| 10 | `numeric_widths` and `register_bindings` fixtures | `tests/integration/positive/` |
| 11 | 3 negative `register` fixtures | `tests/integration/negative/` |
| 12 | 35 fixtures and the standard library migrated to the canonical names | `lib/std`, `tests` |
| 13 | Full suites green | seen below |

## Design notes

**Spellings.** The canonical names are the type names; `i8`..`i64`, `u8`..`u64`,
`f32` and `f64` stay accepted as deprecated aliases so an older source keeps
building, and every diagnostic prints the canonical name. `int` keeps the meaning
it has had since Phase 1 — the machine word (64-bit here), because the ABI,
pointer arithmetic, `sizeof` and the runtime all treat it as one; `int32` names
the 32-bit integer. The standard library and 35 fixtures were migrated.

**Widths and layout.** LLVM carries any integer width, so `int12` lowers to `i12`
and `int4` to `i4`; `float16` is LLVM's `half`. A lone quantized value occupies
the whole bytes its width needs (`int4` one, `int12` two, `int24` three), and an
array of one keeps LLVM's own stride. **Dense bit packing of sub-byte arrays is
not enabled in this phase**: LLVM's array stride for `i4` is one byte per
element, so a packed layout would need masking at every index site, which is the
next phase's work.

**Quantized floats.** `float4`, `float8`, `float12`, `float24` and the `ufloat`
widths are bit patterns of their width, not IEEE values: they lower as integers,
so `as` between a quantized float and an integer of the same width is a bit
pattern move, while converting one to `float`/`double` needs the minifloat
encode/decode helpers and is **not enabled in this phase**.

**Quantized integer casts.** `as` between integers of any width lowers to
truncation or sign/zero extension by width, so `int8 as int4` truncates,
`int4 as int8` sign-extends and `uint4 as int8` zero-extends.

**`register`.** `register let x = ...` and `register var x = ...` declare a
binding with no address:

```nirqoba
register let base = 5;
register var count = 0;
count = count + base;   // 5
```

`&base` is rejected (`cannot take the address of 'base', which was declared with
'register'`), a closure that captures it is rejected (`cannot capture 'base',
which was declared with 'register'`), and an aggregate binding is rejected
(`'register' binds a scalar, not a 'Point'`). Because nothing can address it,
lowering keeps the binding a plain SSA value: no `alloca`, no stack slot, no CDMM
tracking.

## Verification

| Check | Result |
|-------|--------|
| Build (`build/run_build.bat`) | clean |
| `nirqoba --version` | `0.963-beta (Phase 16)` |
| Unit tests | 596 / 596 |
| Integration tests | 959 / 959 (954 after 0.961-beta + 5 new) |

## Known limits in this phase

- Dense bit packing of sub-byte/odd-width arrays is not enabled (see above).
- Minifloat encode/decode to `float`/`double` is not enabled; quantized floats
  are bit patterns and arithmetic on one is not available.
- `register` is a declaration prefix only; it does not apply to parameters or to
  destructuring patterns.
