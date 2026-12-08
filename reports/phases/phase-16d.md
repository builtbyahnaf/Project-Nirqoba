# Macro Phase 16d — Interfaces & Dynamic Dispatch

**Version:** `0.883-beta` -> `0.891-beta`
**Baseline:** `5f9fdc6a` (Phase 16c)
**Date:** 30 November 2026

## 1. Scope delivered

| Step | Deliverable | Status |
|---|---|---|
| 1 | `impl Interface for Type { ... }` parsing and `ImplDecl` | Delivered |
| 2 | `NRQ3036` reservation removed; interfaces and traits are catalogs now | Delivered |
| 2 | Interface validation (signatures only) and impl validation | Delivered |
| 3 | Interface values lowered as `{ data_ptr, vtable_ptr }` | Delivered |
| 3 | Per-implementation method table built at the coercion site | Delivered |
| 3 | Dynamic dispatch through the table with the object as implicit `self` | Delivered |
| 4 | Fixtures, version bump, this report | Delivered |

## 2. Declarations

```nirqoba
interface Shape {
    int function area();
    string function label();
}

impl Shape for Rect {
    int function area() { return self.width * self.height; }
    string function label() { return "rect"; }
}
```

`trait` declares the same thing under the other spelling and is usable wherever an
interface is. `impl` stays an ordinary identifier (`impl Shape for Rect`), so no
keyword was reserved for it.

Each impl method is flattened exactly as a class method is: the body becomes the
function `<Type>_<Interface>_<method>` whose first parameter is `self: ptr <Type>`.
The method is checked, lowered and named by the ordinary function rules, and it is
also registered as the type's own method, so `rect.area()` resolves statically to the
same body the table points at.

## 3. Validation

* An interface must declare each method once. `impl` must implement every declared
  method with the same return type and the same parameter types; a missing method is
  reported with the list the interface declares, an extra one as not belonging to the
  interface, and a signature difference parameter by parameter.
* The target of an impl must be a struct and the named interface must exist; a second
  `impl` of the same pair is a duplicate.
* A concrete value may stand for an interface it implements in a binding, an argument,
  an assignment and a `return` that yields an interface-shaped value. A `return` of a
  concrete local as an interface is rejected: the object would die with the returning
  frame, leaving the caller with a dangling object pointer.

## 4. Representation and dispatch

An interface value is the struct `{ data: ptr, vtable: ptr }`, so it lives in an
ordinary slot and needs no special layout rule.

At a coercion the object's address is taken (a value is first stored in a slot of its
own) and a table is built beside it: one function pointer per interface method, in
declaration order, each an address-of the flattened method. The two addresses are
packed into the interface value.

A call on an interface value is: extract the object pointer, extract the table
pointer, index the table by the method's declared position, load the entry, and call
it with the object pointer as the first argument. The index is a property of the
interface, so every type implementing it agrees on every entry.

## 5. Tests

Positive: `interface_dynamic_dispatch` (two types, one interface, dispatched through a
function parameter), `interface_argument_coercion` (a trait, with the concrete value
coerced at the call), `interface_local_dispatch` (a binding coerced to its interface).

Negative: `impl_missing_method`, `impl_signature_mismatch`, `impl_unknown_method`,
`interface_return_concrete`. The two former `NRQ3036` fixtures
(`trait_reserved`, `interface_reserved`) are removed because the reservation is gone.

## 6. Known boundaries

* Interface method tables are materialised per coercion rather than as one static
  global per implementation; the semantics are the same and no global-storage support
  was needed, but a hot loop that coerces on every iteration pays for the table each
  time.
* An interface cannot be returned from a frame that owns the object it refers to; the
  object must already outlive the return (a interface-shaped parameter or binding
  passed through is fine).
* Methods whose parameters are themselves interface types are not converted
  implicitly at the dispatch call; pass an interface-shaped value.
* Interface values carry no ownership: nothing releases the object they refer to, so a
  program keeps the object itself alive by keeping its binding alive.
