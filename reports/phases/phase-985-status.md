# Phase 0.985-beta - status

The release label is now `0.985-beta` (`CMakeLists.txt`) and `NIRQOBA_PHASE` is
`18`. The last P1 gap on the language surface is closed: a struct can cross the
C FFI boundary by value, a declaration can describe a variadic C symbol, and the
CDMM honours which side owns a field across that boundary.

## `@repr(C)`: working

```nrqba
@repr(C)
struct Sample {
    int32 number;
    float scale;
}
```

`Parser` reads the annotation before `struct` (and only before `struct`, because
it describes field layout), `StructDecl::is_repr_c` carries it, and
`Type::is_repr_c` keeps it on the type and the catalog entries.
`aggregate_physical_order` returns the identity for a repr(C) struct, so the
fields keep declaration order with the C ABI's padding. A struct without the
annotation keeps the language's widest-first order, which is why a by-value FFI
parameter rejects it: the callee would read a layout the caller never wrote.

## Passing a struct by value

`check_external_call` accepts a struct parameter whose argument has the same
type. The lowering coerces the value to the Windows x64 shape the C compiler
uses:

| Struct size | ABI shape |
| --- | --- |
| 1, 2, 4, 8 bytes | copied through a slot, read back as `i8`/`i16`/`i32`/`i64` |
| larger | passed as a pointer to the caller's copy |

`ffi_repr_c_struct` passes `{ int32, float }` to a C function and reads `9`;
before the coercion the same fixture read `0`, because LLVM's own aggregate
lowering split the pair across `ECX` and `XMM1` while MSVC passed it in `RCX`.

## Ownership across the boundary

| Direction | Who releases the fields | How |
| --- | --- | --- |
| Nirqoba -> C | C | the binding is marked as an ownership transfer and its drop walk stands down |
| C -> Nirqoba | Nirqoba | the binding owns the returned struct and its walk releases the fields at scope exit |

`type_owns_release` is the predicate both directions read: owned text, owned and
dynamic arrays, `soa<T>`, `owned ptr<T>`, shared and managed references, and
any struct/tuple/ADT that carries one. Passing such a struct by value requires
the argument to name a live tracked binding; a borrowed, moved or
borrow-conflicted one is rejected. Passing a struct of plain data crosses as a
value with no ownership question at all.

`ffi_struct_ownership` prints `1 / 11 / 1 / 0`: one live text before the call,
one after (C holds it), zero once C releases it, and the frame exit adds no
second release. `ffi_struct_return_ownership` prints `returned / 1 / 0`: the
returned buffer is released by the language's own walk when its scope exits.

## Variadics

`extern "C" int32 function printf(ptr byte format, ...);`

`...` is a token (`DotDotDot`), `FunctionDecl::is_variadic` records it, and the
signature carries it through `CallExpr` to the TIR call. Each argument past the
fixed prefix keeps its own type, promoted the way a C call promotes it:

- `float` -> `double`,
- `bool`, `char`, `int8`, `int16` and the unsigned siblings -> `int` (or
  `uint` for the unsigned ones),
- everything else unchanged (`int`, pointers, `string`, C function pointers).

The declaration and the call are emitted with the variadic function type and
the `var_callee_type` attribute, which is what MLIR's LLVM dialect needs to
lower a call whose operands outnumber the declared parameters. A variadic
parameter list on a non-`extern` function is rejected. `extern "C"` is accepted
as a spelling of the ABI; any other name is rejected, because C is the only ABI
the backend emits.

`ffi_variadic_printf` prints `42 variadic 1.50 2.5`, including the promoted
`float`.

## Runtime

`runtime/src/ffi.cpp` gained three C entry points the fixtures link against:
`nrq_ffi_sample_scale` (the struct-by-value check), `nrq_ffi_text_make` (a
returned struct of owned text) and `nrq_ffi_text_hold` / `nrq_ffi_text_release`
(the handoff and its single release). The link line now names
`legacy_stdio_definitions.lib`, where the UCRT keeps `printf`.

## Verification

| Check | Result |
| --- | --- |
| Unit tests | 600 ran, 600 passed |
| Integration suite | 994 total, 994 passed, 0 failed, 0 skipped |
| `nirqoba --version` | `0.985-beta (Phase 18)` |

Not yet covered: a struct larger than 8 bytes passed by value (the pointer
shape is implemented but no fixture links a C function that takes one), a struct
returned from C whose size is not 8 bytes, and variadic arguments of
`int8`/`int16` width, whose promotion is implemented but only `int32`, `float`
and `double` are exercised.
