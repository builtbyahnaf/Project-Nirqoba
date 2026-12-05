# Phase 0.987-beta - status

The release label is `0.987-beta` and `NIRQOBA_PHASE` is `19`. The three P0
gaps the `0.983-beta` object-surface audit named are closed: members carry a
visibility and default to private, a type with private state can only be built
through a constructor, and a class can be generic.

## Member visibility

| Where | What changed |
| --- | --- |
| `Token` | `KwStatic` and `ColonColon` are lexed. |
| `Parser::parse_class` | `public`/`private` before each field and method; `static` before a method. |
| `Parser::parse_struct` | `public`/`private` before each field. |
| `Parameter` | `visibility`, default `Visibility::Private`. |
| `FunctionDecl` | `is_static`/`set_static`. |
| `ClassDecl` | `type_parameters`/`is_generic`. |

The default is enforced by Sema, not by the parser: a member is private unless
the declaration says otherwise, so an implicit member is never shared by
accident.

## Enforcement

`TypeChecker::check_member_access` rejects a field read from another module,
`check_assignment` reaches the same check for a write, and `check_method_call`
rejects a private method call. `check_struct_init` rejects a literal on a type
with any private field outside its module, which is what makes the constructor
the only way to build the type.

The unit compared is `TypeChecker::checked_module_`, the module the code being
checked was *written* in. A generic function or generic class method cloned from
another module's declaration keeps that declaration's module, so its body may
still read the private state it was written against. `capture_function_state`
saves and restores it round every body.

## Static methods and generic classes

A static method has no implicit `self`; `desugar_class_methods` leaves it out of
the receiver insertion, and `ClassInfo` catalogs it. Calls name the class:

```
Account.new(...)       bank.Account.new(...)       Account::new(...)
```

`check_static_call` resolves the class, requires the method to be static, checks
visibility, arity and argument types, and records the link symbol the
declaration was emitted under (`bank.Account_new` outside the entry module).

A generic class registers as one `GenericStructInfo` with `is_class` set and its
methods as templates. `instantiate_generic_struct` registers the concrete
`StructInfo` and clones every method for it through the existing
`instantiate_generic_function` monomorphization (the class's type variables are
substituted in the signature and the body), with the concrete `ptr Box<S>`
receiver. The bodies are checked from the pending queue once the catalog is
complete.

## Fixtures

| Fixture | Pins |
| --- | --- |
| `positive/encapsulation_constructor` | private balance, public static `new`, public `deposit`/`withdraw`/`current`, multi-file (`10 / 14 / -1 / 8 / 8`) |
| `positive/generic_class_constructor` | `Box<int>` and `Box<string>` from one declaration (`7 / 7 / 9 / one / one / two`) |
| `negative/private_field_read` | reading `balance` outside its module |
| `negative/private_field_write` | writing `balance` outside its module |
| `negative/private_method_call` | calling private `close` outside its module |
| `negative/private_struct_literal` | a literal on a class with a private field |
| `negative/private_struct_field_read` | a literal on a struct with private fields |

The standard library's exposed fields are `public` (`List`, `HashMap`, `Set`,
and the multimodule `Node`); its internal fields stay private, which is the
default.

## Verification

| Check | Result |
| --- | --- |
| Unit tests | 600 ran, 600 passed |
| Integration suite | 1001 total, 1001 passed, 0 failed, 0 skipped |
| `nirqoba --version` | `0.987-beta (Phase 19)` |

Not covered: a generic method that takes its own type arguments inside a
generic class (only the class's type variables are substituted), and a private
field reached through a pointer a public method hands out.
