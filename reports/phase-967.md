# Phase 0.967-beta — Dense Bit-Packing and Minifloat Conversions

Release label `0.963-beta` -> `0.967-beta`.

## What was delivered

| # | Item | Where |
|---|------|-------|
| 1 | `PackedArrayLoad` and `PackedArrayStore` TIR ops | `TIR/IR.h` |
| 2 | `MinifloatEncode` and `MinifloatDecode` cast kinds with their format parameters | `TIR/IR.h` |
| 3 | Packed-element and minifloat-format predicates | `Common/Type.h` |
| 4 | Dense array size: `ceil(length * bits / 8)` | `Lowering/DataLayout.cpp` |
| 5 | Packed array LLVM type: `[bytes x i8]` | `Lowering/TirToMlir.cpp` |
| 6 | Packed read: load byte, shift, mask, sign-extend | `Lowering/TirToMlir.cpp` |
| 7 | Packed write: clear the field, insert the value | `Lowering/TirToMlir.cpp` |
| 8 | Minifloat cast lowering through the runtime routines | `Lowering/TirToMlir.cpp`, `TIR/Builder.cpp` |
| 9 | `sizeof` measures a fixed array (packed when sub-byte) | `Sema/TypeChecker.cpp` |
| 10 | `&array[i]` refused for a packed element | `Sema/TypeChecker.cpp` |
| 11 | Runtime encode/decode of the minifloat patterns | `runtime/src/math.cpp`, `runtime/include/nirqoba/runtime/math.h` |
| 12 | `isize` and `usize` | `Frontend/Token.h`, `Token.cpp`, `Parser.cpp`, `Common/Type.cpp` |
| 13 | 4 positive fixtures and 1 negative | `tests/integration/` |

## Dense packing

The array's storage is the whole bytes its bits need, and the element is a bit
field inside a byte:

```text
sizeof(int4[4])   = 2      two elements per byte
sizeof(int4[1024])= 512
sizeof(t1[8])     = 2      four elements per byte
sizeof(t1[100])   = 25
sizeof(int12[3])  = 6      a byte-multiple width keeps its stride
```

A read at `i` loads the byte at `i * bits / 8`, shifts right by `i * bits % 8`,
masks the field and, for a signed element, sign-extends it from its own width:

```text
byte = load(base + (i * bits) / 8)
field = (byte >> ((i * bits) % 8)) & ((1 << bits) - 1)
field = signed ? ((field << (32 - bits)) >> (32 - bits)) : field
```

A write clears the field's bits and inserts the new value at the same shift, so
the neighbouring element in the byte keeps its value:

```text
byte = load(...)
byte = (byte & ~(mask << shift)) | ((value & mask) << shift)
store(byte, ...)
```

`&array[i]` is refused (`cannot take the address of a packed array element;
read or write it by index`): the element has no byte of its own, and an address
into the byte would name its neighbour as well.

## Minifloat conversion

Each format keeps a sign bit (when it has one), a biased exponent and a mantissa.
Encoding rounds to nearest; decoding rebuilds the value, with zero exponent as a
subnormal and the all-ones exponent as infinity or NaN:

| Type | Sign | Exponent | Mantissa |
|------|------|----------|----------|
| `float4` | 1 | 2 | 1 |
| `float8` | 1 | 4 | 3 |
| `float12` | 1 | 5 | 6 |
| `float24` | 1 | 8 | 15 |
| `ufloat4` | 0 | 2 | 2 |
| `ufloat8` | 0 | 4 | 4 |
| `ufloat12` | 0 | 5 | 7 |
| `ufloat16` | 0 | 6 | 10 |
| `ufloat24` | 0 | 8 | 16 |

Measured round trips:

```text
1.5 as float8 as float          = 1.5          exact
1.25 as float4 as float         = 1.5          rounded up
0.1 as float8 as float          = 0.1015625    three mantissa bits
0.1 as float12 as float         = 0.099609375  six mantissa bits
0.1 as float24 as double        = 0.100000381469727
1234.5 as float24 as double     = 1234.5
3.5 as ufloat8 as float         = 3.5
0.5 as ufloat16 as float        = 0.5
```

## Machine-word spellings

`isize` is the same type as `int`, and `usize` the unsigned word, so no cast is
needed between the spellings and `sizeof(isize)` is `sizeof(int)`.

## Verification

| Check | Result |
|-------|--------|
| Build | clean |
| `nirqoba --version` | `0.967-beta (Phase 16)` |
| Unit tests | 596 / 596 |
| Integration tests | 964 / 964 (959 after 0.963-beta + 5 new) |

## Known limits in this phase

- A packed element is signed- or zero-extended through `i32`: the sign extension
  of a `t1` reads its two-bit pattern, so the three values are `0`, `1` and `-1`.
- Arithmetic on a quantized float is refused; convert to `float` first.
- `int12`/`uint12` keep a two-byte stride inside an array: only the sub-byte
  widths pack, which is the storage the runtime rounds the same way.
