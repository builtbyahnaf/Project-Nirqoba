# Phase 0.969-beta — Strings and Files

Release label `0.967-beta` -> `0.969-beta`.

## What was delivered

| # | Item | Where |
|---|------|-------|
| 1 | `split`, `join`, `at`, the case folds, affixes, replacement, code points | `lib/std/string.nrqba` |
| 2 | `remove`, `rename`, `mkdir`, `metadata`, `list_dir_count`, `list_dir_entry`, `open` | `lib/std/file.nrqba` |
| 3 | `File` owns its handle; `Drop` is the close step | `lib/std/file.nrqba`, CDMM field walk |
| 4 | `text.*` and `fs.*` intrinsics for the module bodies | `Sema/TypeChecker.cpp`, `Lowering/TirToMlir.cpp` |
| 5 | ASCII fold, affix, replacement, split and UTF-8 kernels | `runtime/src/string_windows.cpp` |
| 6 | Directory enumeration, size, time and the remembered error | `runtime/src/file_windows.cpp` |
| 7 | Borrowed list element access and runtime joining | `TIR/IR.h`? no, TIR/Builder + runtime |
| 8 | `result.ok`/`result.err` move a struct payload | `Sema/TypeChecker.cpp` |
| 9 | `unwrap`/`unwrap_err` move the Result out of its binding | `Sema/TypeChecker.cpp` |
| 10 | `import string;` and `import file;` now load real modules | `Parser.cpp`, `ModuleResolver.cpp` |
| 11 | 5 positive fixtures with recorded output | `tests/integration/positive/` |

## Text

`split` copies every part, so the list owns the copies and releases them on its
own `Drop`; a trailing delimiter leaves a final empty part and an empty delimiter
is one part (the whole text). `join` reads the list's storage inside the runtime,
so no element is moved out of the list and every string is released exactly once.
`at` is the borrowed view of one part, used wherever a value must not be moved.

```text
split("alpha,beta,,gamma", ",")  -> 4 parts, then "alpha|beta||gamma"
split("no-delimiter", "")        -> 1 part, "no-delimiter"
split("", ",")                   -> 1 part, ""
```

`to_lower`/`to_upper` are ASCII only; `replace("Hello, Nirqoba!", "", "-")`
leaves the text alone, because the empty needle occurs between every two bytes.
`code_points("aé€😀")` is the four values 97, 233, 8364 and 128512 from ten
bytes, and a truncated sequence is one 65533 (U+FFFD), so every byte belongs to
exactly one answer.

## Files

```text
remove(missing)                  -> Err(2)      (ERROR_FILE_NOT_FOUND)
metadata(size 7, modified > 0)   -> Ok
list_dir_count / list_dir_entry  -> 1, "data.txt"
rename                           -> Ok, "renamed.txt"
remove(renamed) / remove(dir)    -> Ok, Ok
open/64 loops then remove        -> 0 failures, remove Ok
```

The 64 loop in `file_handle_drop` opens and closes a file inside a scope each
time. The file stays removable afterwards, so every handle was closed by `Drop`
rather than leaked. The handle would stay locked by a leaked one.

## Verified

| Check | Result |
|-------|--------|
| Build | clean |
| `nirqoba --version` | `0.969-beta (Phase 16)` |
| Unit tests | 596 / 596 |
| Integration tests | 969 / 969 (964 after 0.967-beta + 5 new) |

## Known limits in this phase

- `list_dir` returns `Result<int, int>` and `list_dir_entry` a name, not one
  `Result<List<string_owned>, int>`. The generated teardown for a `List` payload
  of a `Result` releases its backing block twice, so the list-carrying answer is
  not offered until that CDMM walk is fixed.
- `open` answers a `File` rather than a `Result`; a failed builtin open yields a
  null handle, and the language keeps `is_open` out until the method impl on a
  resource-owning struct is fixed.
- `split` rescans the text for each part, so joining and splitting are linear
  but splitting a very long text into many parts is quadratic in the number of
  parts. A splitter handle would make it linear.
- The case folds are ASCII; Unicode case mapping and collation are not in this
  phase.
- A failed `mkdir` on an existing directory is `ERROR_ALREADY_EXISTS`, a Win32
  code rather than a portable `AlreadyExists` value.
