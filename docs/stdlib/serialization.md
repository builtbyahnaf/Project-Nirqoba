# Serialization and Data Interchange

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

This guide documents the TOML 1.0.0 and RFC 8259 JSON modules added for
Nirqoba V2 Micro-Phase 2. Both modules are stored in `lib/std/`:

- `lib/std/tomlsupport.nrqba` — `import tomlsupport;`
- `lib/std/json.nrqba` — `import json;`

Both are written in Nirqoba and use flat node-pool documents owned by CDMM.
No public API exposes Windows or runtime details. `Nirqoba.toml` parsing by
the compiler is separate; this phase does not change the compiler or runtime.

The TOML module was renamed from `lib/std/toml.nrqba` (`import toml;`) to the
canonical `lib/std/tomlsupport.nrqba` (`import tomlsupport;`) in V2 Micro-Phase
20. Nirqoba has no module re-export mechanism, so the old module name is no
longer available; every standard-library consumer in the repository was
migrated to `tomlsupport`, and all parsing, typed access, diagnostics, builders,
mutation and serialization APIs keep the same names and semantics under the new
module namespace.

---

## 1. Shared design

### 1.1 Structured values

Both modules represent a document as a pool of nodes identified by `int32`
handles. Each node has a kind, an owned string slot, numeric slots, and child
links. TOML nodes store a first-child handle and sibling links. JSON containers
store children as a slice of one shared `child_order` list, with per-container
offset, capacity and count plus a per-node position in its parent; this keeps
insertion order and makes positional access and sibling iteration direct
indexed reads without a recursive value layout. A document releases every owned
string and backing list deterministically when its scope ends.

- A missing or invalid handle is `TOML_NONE` / `JSON_NONE` (`-1`).
- Table entries keep insertion order. Serialization walks that order, so output
  is deterministic for the same document.
- Handles are not references into a separate heap allocation. They stay valid
  while their document is alive, including after other nodes are added.
- Removing a property detaches the node from its parent. The node and its
  strings stay in the pool until the whole document is dropped.

### 1.2 Shared internal helper module

`lib/std/text_codec.nrqba` is an internal module shared by JSON and TOML. It
provides UTF-8 validation, per-sequence length checks, replacement of invalid
bytes with U+FFFD, safe UTF-8 code-point appends, byte-table appends, hex-digit
conversion and hexadecimal escape emission. It has no public document API; use
`json` or `tomlsupport` directly.

### 1.3 Error objects and positions

`JsonError` and `TomlError` have the same shape:

```nrqba
public struct JsonError {
    public int32 line;
    public int32 column;
    public string_owned message;
}

public struct TomlError {
    public int32 line;
    public int32 column;
    public string_owned message;
}
```

Lines and columns are 1-based. Columns count bytes from the start of the line,
not Unicode code points. The first error stops parsing; later text is not
reported. Serialization errors from `try_stringify` use line `0` and column `0`.
The message is an owned string released with the error value.

### 1.4 Limits

- Maximum nesting depth defaults to `128` containers for both formats.
- `parse_with_depth(input, max_depth)` changes the limit per call; a limit below
  `1` is raised to `1`.
- The depth count applies to nested arrays and inline tables in TOML, and to
  arrays and objects in JSON. Since `1.097-psi`, TOML dotted keys and table
  headers are also checked against the limit: `insert_dotted_key` accounts for
  the tables it creates plus the value's container depth, and
  `open_table_header` checks the header path length (plus one for arrays of
  tables). Exceeding the limit fails parsing with the maximum-depth diagnostic
  instead of building a document that could overflow the serializer stack.
- Input is loaded into memory as one string. Neither module is a streaming
  parser.
- TOML integers are signed 64-bit (`int64`). Out-of-range integer tokens are
  rejected. JSON integers that fit in `int64` stay exact; a JSON integer that
  does not fit becomes a `double`. Both formats use IEEE-754 `double` for
  fractional and exponent numbers.

### 1.5 Ownership rules

- A parsed document is returned by value inside `Result.Ok`; the document owns
  all its nodes, strings and list blocks. Dropping the document drops them.
- `doc.as_string(...)`, `doc.entry_key(...)`, `doc.key_at(...)` and
  `tomlsupport.text_of(...)` return borrowed views into the document. Do not use
  a view after the document is dropped.
- `tomlsupport.stringify`, `json.stringify`, `json.stringify_pretty`,
  `json.stringify_node` and `tomlsupport.try_stringify` return a newly owned
  `string_owned` (or a `Result` containing one). Release it with normal scope
  rules.
- Builder functions copy a string value into the pool. A node handle can be
  attached to at most one parent. Since `1.097-psi`, JSON `array_push` /
  `object_set` and TOML `array_push` / `insert_key` / `table_set` reject
  attaching a child to itself, to an ancestor (which would form a cycle), or
  to a second parent while it is still attached; the operation returns `false`
  and preserves the document's sibling and key invariants. Removing an entry
  or replacing it through `object_set`/`table_set` detaches the old node so it
  can be reused later.
- Errors own their message string; dropping the error releases it.

---

## 2. TOML module (`import tomlsupport;`)

Target: **TOML 1.0.0**. The parser is a recursive-descent parser with TOML
table-definition state, not a line-by-line key/value splitter.

### 2.1 Constants

```nrqba
public const int32 TOML_STRING = 1;
public const int32 TOML_INTEGER = 2;
public const int32 TOML_FLOAT = 3;
public const int32 TOML_BOOL = 4;
public const int32 TOML_DATETIME = 5;
public const int32 TOML_LOCAL_DATETIME = 6;
public const int32 TOML_LOCAL_DATE = 7;
public const int32 TOML_LOCAL_TIME = 8;
public const int32 TOML_ARRAY = 9;
public const int32 TOML_TABLE = 10;
public const int32 TOML_NONE = -1;
public const int32 TOML_DEFAULT_MAX_DEPTH = 128;
```

### 2.2 Date/time value

```nrqba
public struct TomlDateTime {
    public int32 year;
    public int32 month;
    public int32 day;
    public int32 hour;
    public int32 minute;
    public int32 second;
    public int32 nanosecond;
    public bool has_date;
    public bool has_time;
    public bool has_offset;
    public int32 offset_minutes;
}
```

| TOML form | Kind | `has_date` | `has_time` | `has_offset` |
|---|---|---|---|---|
| Offset date-time | `TOML_DATETIME` | true | true | true |
| Local date-time | `TOML_LOCAL_DATETIME` | true | true | false |
| Local date | `TOML_LOCAL_DATE` | true | false | false |
| Local time | `TOML_LOCAL_TIME` | false | true | false |

`nanosecond` is the fractional second padded or truncated to 9 digits.
`offset_minutes` is signed minutes east of UTC. The parser validates month and
day (including leap years), hour 0–23, minute 0–59, second 0–59, offset range
and the exact ISO-8601-like spelling accepted by TOML 1.0.0. It accepts `T`,
`t` or one space between date and time, and `Z` or `z` for UTC.

### 2.3 Parsing API

```nrqba
public result.Result<TomlDocument, TomlError> function parse(string input);
public result.Result<TomlDocument, TomlError> function parse_with_depth(
    string input,
    int32 max_depth
);
public result.Result<TomlDocument, TomlError> function parse_file(string path);
```

- `parse(input)`: parses one complete document with the default depth limit.
- `parse_with_depth(input, max_depth)`: same with an explicit depth limit.
- `parse_file(path)`: legacy convenience wrapper that reads a UTF-8 file through
  `fs.read_text` and parses it. A read failure returns `TomlError` at line 1,
  column 1 with the filesystem error code in the message; its result type is
  unchanged for existing callers. New code should prefer `load_file`, which
  classifies filesystem and parse failures separately and preserves the path.

#### File loading API

```nrqba
public const int32 TOML_FILE_IO = 1;
public const int32 TOML_FILE_PARSE = 2;

public struct TomlFileError {
    public int32 kind;
    public string_owned path;
    public int32 line;
    public int32 column;
    public int32 io_code;
    public string_owned message;
}

public result.Result<TomlDocument, TomlFileError> function load_file(string path);
public result.Result<TomlDocument, TomlFileError> function load_file_with_depth(
    string path,
    int32 max_depth
);
public string function file_error_kind_name(int32 kind);
public string_owned function format_file_error(borrow ptr TomlFileError error);
```

- `load_file(path)` reads the complete file as UTF-8 text through `fs.read_text`
  and parses it with the default nesting limit. `load_file_with_depth` takes an
  explicit limit; a limit below `1` is raised to `1`.
- Failure kinds are separate: `TOML_FILE_IO` means the path could not be read
  and no TOML was parsed (`io_code` is the platform `fs` error code, line and
  column are `1`); `TOML_FILE_PARSE` means the file was read but its TOML syntax
  is invalid (`io_code` is `0`, line and column are the parser's 1-based
  position). `message` is `"unable to read TOML file: <reason> (error N)"` for
  I/O failures and the parser message for syntax failures. Missing files,
  unreadable paths and directories therefore report `TOML_FILE_IO` rather than
  crashing or being misclassified as malformed TOML.
- `error.path` is an owned copy of the caller's path, so it stays valid after
  the call. `path` is not normalized or resolved against a hidden current
  directory: `load_file` reads exactly the path it is given and performs no
  global or cached state lookup.
- An empty file is a valid empty TOML document; a large file is read whole into
  memory before parsing, since the parser is not streaming.
- The reader's file contents are owned by the call and released when it
  returns. On success the returned `TomlDocument` owns all nodes and strings; on
  failure the returned `TomlFileError` owns `path` and `message`, which are
  released with the error value.
- `file_error_kind_name(kind)` returns `"io"`, `"parse"` or `"unknown"`.
  `format_file_error` returns an owned string formatted as
  `path:line:column: message`.

A leading UTF-8 BOM is accepted. Input must be valid UTF-8; invalid byte
sequences are rejected before parsing. Newlines may be LF or CRLF. A bare CR is
rejected.

#### Supported TOML syntax

- Comments (`#` to end of line), spaces and tabs. Comments are rejected inside
  strings only where the string itself is malformed; `#` inside a string is
  data.
- Bare keys (`A-Z`, `a-z`, `0-9`, `_`, `-`), basic quoted keys, literal quoted
  keys, dotted keys with optional whitespace around dots, and quoted segments
  containing dots or spaces.
- Basic strings with `\b`, `\t`, `\n`, `\f`, `\r`, `\"`, `\\`, `\uXXXX` and
  `\UXXXXXXXX`; literal strings with no escapes.
- Multiline basic and literal strings, including trimming of the first newline
  after the opening delimiter, embedded single/double quotes (up to two before
  the closing delimiter), and line-ending backslash trimming in multiline basic
  strings.
- Decimal integers with optional sign, underscores between digits, and
  unsigned `0x`, `0o`, `0b` prefixed integers. Leading zeros are rejected for
  decimal values; signs on non-decimal integers are rejected.
- Floats with fraction and/or exponent, underscores between digits, and
  `inf`, `+inf`, `-inf`, `nan`, `+nan`, `-nan`.
- Booleans `true` and `false`.
- Offset date-time, local date-time, local date and local time values.
- Arrays spanning lines, with comments and a trailing comma permitted.
- Inline tables on one line, with dotted keys allowed, no newlines and no
  trailing comma.
- Standard tables `[a.b]`, nested tables, implicit parent tables, arrays of
  tables `[[a.b]]`, and sub-tables under the most recent array element.

#### Table and duplicate rules enforced

- A key cannot be defined twice, including through dotted keys.
- A table header cannot redefine an explicit table, a table created by dotted
  keys, or an inline table.
- An implicit table created only as a parent in `[a.b]` can later be declared
  with `[a]`; a table declared with `[a]` cannot be declared again.
- A table cannot be redefined as an array of tables (`[a]` then `[[a]]`) and an
  array of tables cannot be redefined as a table.
- Inline tables are immutable: later dotted keys or headers cannot extend them.
- Dotted keys cannot cross a non-table value.
- Arrays of tables append one table per `[[name]]`; nested `[name.child]` and
  `[[name.child]]` headers attach to the most recent element of `name`.

Unsupported TOML 1.0.0 behavior is reported as an error, not guessed. TOML 1.1
features are outside this phase.

### 2.4 `TomlDocument` builder and access API

```nrqba
public class TomlDocument {
    public static function create() -> TomlDocument;
    public int32 function root();
    public void function set_root(int32 node_id);
    public int32 function node_count();

    public int32 function make_string(string value);
    public int32 function make_integer(int64 value);
    public int32 function make_float(double value);
    public int32 function make_bool(bool value);
    public int32 function make_datetime_text(int32 date_kind, string raw);
    public int32 function make_array();
    public int32 function make_aot_array();
    public int32 function make_table();

    public bool function array_push(int32 arr_id, int32 child_id);
    public bool function table_set(int32 table_id, string key, int32 child_id);
    public bool function table_remove(int32 table_id, string key);
    public bool function insert_key(int32 table_id, string key, int32 child_id);

    public int32 function kind(int32 id);
    public bool function is_string(int32 id);
    public bool function is_integer(int32 id);
    public bool function is_float(int32 id);
    public bool function is_bool(int32 id);
    public bool function is_datetime(int32 id);
    public bool function is_array(int32 id);
    public bool function is_table(int32 id);
    public bool function is_array_of_tables(int32 id);
    public bool function is_aot(int32 id);

    public string function as_string(int32 id);
    public string function text_of(int32 id);
    public int64 function as_integer(int32 id);
    public double function as_float(int32 id);
    public bool function as_bool(int32 id);
    public TomlDateTime function as_datetime(int32 id);
    public int32 function len(int32 id);

    public int32 function get(int32 table_id, string key);
    public int32 function find_key(int32 table_id, string key);
    public bool function has_key(int32 table_id, string key);
    public string function key_at(int32 table_id, int32 index);
    public int32 function at(int32 container_id, int32 index);
    public int32 function first_child_of(int32 id);
    public int32 function last_child_of(int32 id);
    public int32 function next_sibling_of(int32 id);
    public string function entry_key(int32 id);

    public void function set_location(int32 id, int32 line, int32 column);
    public int32 function line_of(int32 id);
    public int32 function column_of(int32 id);
}
```

Parameter and return notes:

- `create()` creates a document whose root is an empty table with state
  `EXPLICIT`. `root()` returns its handle. `set_root(node_id)` accepts only a
  valid table node.
- `make_*` append a node and return its handle. `make_integer` stores an exact
  `int64`; `make_float` stores `double`. `make_datetime_text` accepts one of
  kinds `TOML_DATETIME`..`TOML_LOCAL_TIME` and stores validated text; invalid
  kinds return `TOML_NONE`. The parser validates the text it passes.
- `make_aot_array()` creates an array marked as an array of tables. Tables
  appended to it are serialized as repeated `[[name]]` headers.
- `table_set` inserts or replaces a key. Replacement keeps the key's position
  and detaches the previous node. `insert_key` adds only a new key and returns
  `false` for duplicates. `table_remove` detaches a key and returns whether it
  existed. All three reject invalid handles, cycles (self or ancestor
  attachment) and children that are already attached elsewhere.
- `array_push` appends a child node to an array (ordinary or array of tables).
  It rejects cycles and already-attached children in the same way.
- Since `1.097-psi`, tables keep an internal open-addressing key index in
  addition to the sibling list, so `find_key`/`get`/`has_key` do not scan every
  sibling of a wide table. Stale slots are validated against the live parent
  link and entry key before a match is returned, and the index is rebuilt when
  it grows; removal and replacement remain correct without eagerly erasing
  slots. `find_key` still returns `TOML_NONE` for non-tables and missing keys.
- `kind` returns a `TOML_*` constant or `TOML_NONE` for an invalid handle.
- Type inspectors return `false` for an invalid or mismatched handle.
- `as_string` returns `""` unless the node is a string. `text_of` returns raw
  text for string and date/time nodes, otherwise `""`. `as_integer`,
  `as_float`, `as_bool` return zero/false on mismatch. `as_datetime` returns a
  zeroed `TomlDateTime` for non-date nodes.
- `len` returns child count for tables/arrays, byte length for strings, and `0`
  otherwise.
- `get`/`find_key` return the child handle or `TOML_NONE`. `at` indexes either
  an array or a table's entry order. `key_at` returns the key of a table entry.
  `entry_key` returns the key stored on a child node.
- `set_location` records a 1-based source position for a node; the parser sets
  it while parsing. `line_of` and `column_of` return the stored line and byte
  column, or `0` for builder-created nodes without a source position or for an
  invalid handle.
- Internal parser state helpers (`table_state`, `set_table_state`,
  `make_table_with_state`) are public so the module's free functions can use
  them; application code normally does not call them.

### 2.5 TOML serialization API

```nrqba
public string_owned function stringify(borrow mut ptr TomlDocument doc);
public result.Result<string_owned, TomlError> function try_stringify(
    borrow mut ptr TomlDocument doc
);
```

`stringify` emits deterministic TOML from the document root:

- Root scalar/array values come first in insertion order, then standard child
  tables in order, then arrays of tables in order.
- Bare keys are emitted unquoted when they contain only `A-Z`, `a-z`, `0-9`,
  `_` or `-`; all other keys use escaped basic quoted keys. Header paths use the
  same escaping.
- Strings use escaped basic strings with quotes, backslashes and control
  characters escaped; valid Unicode is written as UTF-8.
- Integers use decimal digits. Floats always keep a decimal point or exponent
  (for example `2.0`, not `2`), and `inf`/`nan` stay TOML special floats.
- Booleans use `true`/`false`. Date/time nodes emit their validated source text.
- Arrays and inline tables use `[...]` and `{...}` value syntax. Tables that
  appeared as inline tables in the source are serialized as standard table
  headers, and dotted-key tables become standard headers; the parsed structure
  is equivalent and round-trips.
- Arrays of tables emit one `[[path]]` header per element, with nested headers
  under each element.

`stringify` replaces invalid UTF-8 bytes in strings and keys with U+FFFD so the
output stays valid UTF-8/TOML. `try_stringify` rejects any invalid UTF-8 string
or key with `Err` at line 0, column 0 instead. Both functions preserve the
window of supported values; parse → stringify → parse round trips are covered by
the integration fixtures.

### 2.6 Typed configuration access and diagnostics

The typed helpers sit on top of the existing `TomlDocument` node pool. They do
not parse a second time, copy the document or re-serialize it, and they stay
schema-agnostic: required keys, allowed-key sets and value ranges are chosen by
the consumer such as a project manifest loader.

```nrqba
public const int32 TOML_DIAG_MISSING = 1;
public const int32 TOML_DIAG_TYPE = 2;
public const int32 TOML_DIAG_STRUCTURE = 3;
public const int32 TOML_DIAG_UNEXPECTED = 4;
public const int32 TOML_DIAG_VALUE = 5;

public struct TomlDiagnostic {
    public int32 code;
    public string_owned path;
    public int32 line;
    public int32 column;
    public string_owned expected;
    public string_owned actual;
    public string_owned message;
}

public enum TomlLookup<T> {
    Found(T),
    Missing,
    Invalid(TomlDiagnostic)
}

public struct TomlSection {
    public int32 node;
    public string_owned path;
}
```

- `TomlSection` is a node handle plus its TOML-style diagnostic path. The
  handle is valid only while the document that produced it lives.
- `TomlLookup<T>` separates an absent key (`Missing`) from a present key that
  cannot satisfy the requested type (`Invalid`). `Found` carries the typed
  value. A found `string` is a borrowed view into the document.
- `TomlDiagnostic.path` quotes non-bare keys as TOML does and uses `[index]`
  for array elements, for example `package.name`, `package."build-mode"` or
  `target[1].path`. `line` and `column` are 1-based positions of a parsed value
  or table header; they are `0`/`0` for builder-created nodes and unavailable
  locations. Missing-key diagnostics use the parent section's position.
- `expected` and `actual` hold the expected type name and the actual kind name
  (`string`, `integer`, `float`, `boolean`, `datetime`, `local_datetime`,
  `local_date`, `local_time`, `array`, `array of tables`, `table` or
  `missing`). `message` is human-readable context. Type diagnostics repeat the
  expected/found wording in both `message` and the formatted diagnostic suffix.

Section constructors and name helpers:

```nrqba
public TomlSection function root_section(borrow mut ptr TomlDocument doc);
public TomlSection function section(int32 node_id, string path);
public string function kind_name(int32 kind);
public string function diagnostic_code_name(int32 code);
```

`root_section` returns the root table with an empty path. `section` wraps a
known node handle with a caller-supplied path; the caller keeps the document
alive. Child sections append TOML-quoted keys to the parent path. `kind_name`
and `diagnostic_code_name` map constants to the names above and to
`missing_key`, `type_mismatch`, `invalid_structure`, `unexpected_key` and
`invalid_value`.

Optional and required lookups, each taking
`(borrow mut ptr TomlDocument doc, borrow ptr TomlSection parent, string key)`:

```nrqba
public TomlLookup<string> function optional_string(...);
public TomlLookup<int64> function optional_integer(...);
public TomlLookup<double> function optional_float(...);
public TomlLookup<bool> function optional_bool(...);
public TomlLookup<TomlDateTime> function optional_datetime(...);
public TomlLookup<TomlSection> function optional_array(...);
public TomlLookup<TomlSection> function optional_array_of_tables(...);
public TomlLookup<TomlSection> function optional_table(...);

public result.Result<string, TomlDiagnostic> function require_string(...);
public result.Result<int64, TomlDiagnostic> function require_integer(...);
public result.Result<double, TomlDiagnostic> function require_float(...);
public result.Result<bool, TomlDiagnostic> function require_bool(...);
public result.Result<TomlDateTime, TomlDiagnostic> function require_datetime(...);
public result.Result<TomlSection, TomlDiagnostic> function require_array(...);
public result.Result<TomlSection, TomlDiagnostic> function require_array_of_tables(...);
public result.Result<TomlSection, TomlDiagnostic> function require_table(...);
```

- Required lookups return the typed value or `Err` with the same diagnostic an
  optional lookup would place in `Invalid`; for an absent key the error is
  `TOML_DIAG_MISSING` at the parent section position.
- An optional lookup whose parent section is not a table returns
  `Invalid`/`Err` with `TOML_DIAG_STRUCTURE`.
- There is no implicit conversion: an integer is not accepted as a float, a
  float is not accepted as an integer, and strings are not parsed into numbers
  or booleans. Exact `int64` values, special floats, and date/time kind flags,
  nanoseconds and offsets pass through unchanged from the node storage.

Nested traversal and existing-node value checks:

```nrqba
public result.Result<TomlSection, TomlDiagnostic> function element_section(
    borrow mut ptr TomlDocument doc,
    borrow ptr TomlSection array_section,
    int index
);
public result.Result<TomlSection, TomlDiagnostic> function element_table(
    borrow mut ptr TomlDocument doc,
    borrow ptr TomlSection array_section,
    int index
);
public result.Result<string, TomlDiagnostic> function value_string(...);
public result.Result<int64, TomlDiagnostic> function value_integer(...);
public result.Result<double, TomlDiagnostic> function value_float(...);
public result.Result<bool, TomlDiagnostic> function value_bool(...);
public result.Result<TomlDateTime, TomlDiagnostic> function value_datetime(...);
```

- `element_section` indexes an array and reports non-array or out-of-bounds
  access as `TOML_DIAG_STRUCTURE`, with path `arr[index]` for an element.
- `element_table` additionally requires the element to be a table; it is the
  traversal primitive for `[[array_of_tables]]` entries.
- `value_string`, `value_integer`, `value_float`, `value_bool` and
  `value_datetime` type-check a section's existing node without another key
  lookup. They take `(borrow mut ptr TomlDocument doc, borrow ptr TomlSection section_value)`.

Strict keys, consumer value errors and formatting:

```nrqba
public result.Result<bool, TomlDiagnostic> function validate_allowed_keys(
    borrow mut ptr TomlDocument doc,
    borrow ptr TomlSection section_value,
    borrow ptr list.List<string_owned> allowed
);
public TomlDiagnostic function value_error(
    borrow mut ptr TomlDocument doc,
    borrow ptr TomlSection section_value,
    string message
);
public string_owned function format_diagnostic(borrow ptr TomlDiagnostic diagnostic);
```

- `validate_allowed_keys` walks table entries in insertion order and returns
  `Err` with `TOML_DIAG_UNEXPECTED` for the first key not in `allowed`. A
  non-table section returns `TOML_DIAG_STRUCTURE`. The consumer decides which
  keys are allowed at each schema level.
- `value_error` builds a `TOML_DIAG_VALUE` diagnostic at the section's path and
  position for semantic checks such as version spelling or numeric ranges. It
  does not inspect the value itself; the consumer decides whether the check
  failed.
- `format_diagnostic` returns an owned string formatted as
  `path:line:column: message`, appending ` (expected X, found Y)` when
  `expected` is non-empty. An empty path is printed as `<root>`.

All helpers borrow the document and section; none mutates the document, and
none adds schema rules to the generic parser.

---

## 3. JSON module (`import json;`)

Target: **RFC 8259**. The module rejects malformed input instead of accepting
it silently.

### 3.1 Constants and value kinds

```nrqba
public const int32 JSON_NULL = 0;
public const int32 JSON_BOOL = 1;
public const int32 JSON_NUMBER = 2;
public const int32 JSON_STRING = 3;
public const int32 JSON_ARRAY = 4;
public const int32 JSON_OBJECT = 5;
public const int32 JSON_NONE = -1;
public const int32 JSON_DEFAULT_MAX_DEPTH = 128;
```

### 3.2 Parsing API

```nrqba
public result.Result<JsonDocument, JsonError> function parse(string input);
public result.Result<JsonDocument, JsonError> function parse_with_depth(
    string input,
    int32 max_depth
);
public result.Result<JsonDocument, JsonError> function parse_file(string path);
```

- `parse` requires one complete JSON value with optional RFC 8259 whitespace.
  Trailing non-whitespace content is an error.
- `parse_with_depth` sets the nesting limit for this call.
- `parse_file` reads a UTF-8 file with `fs.read_text`; read failures become
  `Err` at line 1, column 1 with the filesystem error code in the message.

Parsing behavior:

- Input must be valid UTF-8. Truncated sequences, overlong encodings, UTF-8
  surrogates and code points above U+10FFFF are rejected.
- Values: objects, arrays, strings, numbers, `true`, `false` and `null`.
- Strings: `\"`, `\\`, `\/`, `\b`, `\f`, `\n`, `\r`, `\t`, `\uXXXX`, UTF-16
  surrogate pairs, raw UTF-8. Unescaped control bytes below 0x20 are rejected.
  Lone or malformed surrogates are rejected. The `\u0000` NUL escape is
  rejected explicitly because Nirqoba strings cannot store embedded NUL bytes.
- Numbers follow strict JSON grammar: no leading `+`, no leading zero before
  another digit, a digit required after `.` and after an exponent marker, and
  digits required in the exponent. An integer token without fraction/exponent
  that fits in `int64` is accumulated directly from the input bytes without
  allocating a substring and stored exactly as an integer node. Out-of-range
  integers and fractional/exponent forms are parsed from one exact-length copy
  and stored as `double`; if a value overflows to infinity it becomes a
  non-finite number node (see serialization below).
- Duplicate object keys use the last value while keeping the original key
  position. Insertion order is preserved.
- Comments and trailing commas are rejected.

### 3.3 Serialization API

```nrqba
public string_owned function stringify(borrow mut ptr JsonDocument doc);
public string_owned function stringify_pretty(
    borrow mut ptr JsonDocument doc,
    int32 indent
);
public string_owned function stringify_node(
    borrow mut ptr JsonDocument doc,
    int32 node_id
);
public result.Result<string_owned, JsonError> function try_stringify(
    borrow mut ptr JsonDocument doc
);
```

- `stringify` emits compact JSON for the document root.
- `stringify_pretty` emits pretty JSON with `indent` spaces per nesting level;
  a negative indent is treated as `0`. Arrays and objects with no entries emit
  `[]` and `{}` on one line.
- `stringify_node` emits compact JSON for any node in the document.
- Object keys and entries are emitted in insertion order.
- Exact integer nodes emit `int64` decimal digits. Double nodes use
  `string.from_float` formatting.
- Strings escape quote, backslash and control characters (`\b`, `\f`, `\n`,
  `\r`, `\t`, and other controls as `\u00XX`). Since `1.151-beta`, valid UTF-8
  is emitted directly through a plain-run scan that copies each unescaped
  segment into the builder with `string_builder.append_range` (a direct
  range copy, no intermediate owned slice); valid text skips the sanitized
  copy, while invalid text is sanitized to U+FFFD first. Parser plain string
  segments use the same range-copy builtin. UTF-8 validation skips runs of ASCII
  bytes in a tight loop, which covers the common JSON case before parsing and
  escaped-string output. Control characters use a static two-digit hex table
  for `\u00XX` without per-digit string allocation.
- RFC 8259 has no NaN or Infinity. Plain serialization emits `null` for a
  non-finite number so output stays valid JSON. `try_stringify` rejects a
  non-finite number with `Err` at line 0, column 0.
- Plain serialization replaces invalid UTF-8 bytes in strings and keys with
  U+FFFD. `try_stringify` rejects invalid strings or keys with `Err` at line 0,
  column 0. Use `try_stringify` when the input must be valid without silent
  replacement.
- Since `1.151-beta`, checked serialization tracks a conservative
  `may_be_unserializable` hint on the document. Parsing a complete validated
  input leaves the hint clear, so `try_stringify` uses a single strict
  traversal (`write_node_strict`) that validates numbers and UTF-8 while
  encoding. Public builders and mutators that accept text set the hint without
  scanning it, and a non-finite `make_number` sets it immediately. A flagged
  document first runs a validation-only pass and then the original non-strict
  serializer, so a late invalid value does not pay for serializing the whole
  prefix. Ordinary `stringify` remains the non-strict traversal with no
  validation branches. Parser-internal helpers bypass the public-API hint
  update because the parser already validated the complete UTF-8 input.

### 3.4 `JsonDocument` API

```nrqba
public class JsonDocument {
    public static function create() -> JsonDocument;
    public int32 function root();
    public void function set_root(int32 node_id);
    public int32 function node_count();

    public int32 function make_null();
    public int32 function make_bool(bool value);
    public int32 function make_number(double value);
    public int32 function make_int(int64 value);
    public int32 function make_string(string value);
    public int32 function make_array();
    public int32 function make_object();

    public bool function array_push(int32 arr_id, int32 child_id);
    public bool function object_set(int32 obj_id, string key, int32 child_id);
    public bool function object_remove(int32 obj_id, string key);

    public int32 function kind(int32 id);
    public bool function is_null(int32 id);
    public bool function is_bool(int32 id);
    public bool function is_number(int32 id);
    public bool function is_integer(int32 id);
    public bool function is_string(int32 id);
    public bool function is_array(int32 id);
    public bool function is_object(int32 id);

    public bool function as_bool(int32 id);
    public double function as_number(int32 id);
    public int64 function as_int(int32 id);
    public string function as_string(int32 id);
    public int32 function len(int32 id);

    public int32 function get(int32 obj_id, string key);
    public bool function has_key(int32 obj_id, string key);
    public int32 function at(int32 container_id, int32 index);
    public string function key_at(int32 obj_id, int32 index);
    public int32 function value_at(int32 obj_id, int32 index);
    public int32 function first_child_of(int32 id);
    public int32 function next_sibling_of(int32 id);
    public string function entry_key(int32 id);
}
```

Notes:

- `make_int` stores an exact signed 64-bit integer. `make_number` stores a
  `double`; the two kinds share `is_number`. `is_integer` is true only for the
  exact integer storage. This lets `9007199254740993` survive parse and
  serialize without double rounding.
- `object_set` inserts a new key or replaces an existing key in place (same
  position). `object_remove` detaches a key and returns whether it existed.
  Duplicate keys parsed from input follow the same rule: the last value wins
  and the key keeps its first position.
- Since `1.097-psi`, `array_push` and `object_set` maintain parent links and
  reject attaching the parent to itself, attaching an ancestor (a cycle), or
  attaching a child that is already attached to another parent; they return
  `false` without modifying the document. Replacement and removal detach the
  old node before attaching or returning.
- Objects keep a lazy internal open-addressing key index in addition to their
  ordered child slice, so `get`/`has_key` do not walk every entry. The index is
  empty until the first object entry is added, starts at 16 slots, validates
  slots against the live parent and entry key, and doubles when an insertion
  would pass half capacity. Since `1.151-beta`, growth and shrink use a
  slot-table `index_rehash` (scanning the occupied old table) instead of
  rebuilding from the whole node pool. Replacing an existing key updates its
  index slot in place and keeps its child position. Removing a key uses
  backward-shift deletion to close the probe hole, so stale slots do not
  accumulate under replace/remove churn.
- Large object indices shrink after bulk removals: when a table above 1024
  slots has fewer than `capacity / 64` live entries, `object_remove` rehashes
  it down to the larger of 1024 slots and the power of two that keeps load at
  or below one half. The 1024-slot floor deliberately leaves smaller tables
  alone (including a 512-entry object that is cleared and repopulated), trading
  negligible memory there for avoiding repeated re-growth rehashes. One bulk
  removal therefore normally causes a single shrink rebuild. This addresses the
  former unbounded-growth-after-removals limit while keeping the public API and
  entry order unchanged.
- `get`/`has_key` look up object properties. `at` indexes array elements or
  object entries by insertion order through the direct child slice; `key_at`
  returns an entry key and `value_at` is an alias of `at`.
  `first_child_of`/`next_sibling_of` read the same slice through the node's
  parent position. Removing an object entry shifts the later children in that
  container's slice to keep insertion order compact, so removal is linear in
  the number of following siblings; replacement and positional reads are
  direct. This is the measured tradeoff for making positional access and
  sibling iteration constant-time.
- `as_bool`, `as_number`, `as_int`, `as_string` return zero/false/`""` on a
  mismatched kind. `as_int` returns the exact integer for integer nodes and
  truncates a double (use `as_number` for floating-point values).
- `len` is child count for arrays/objects, byte length for strings, and `0` for
  other kinds. `kind` returns `JSON_NONE` for invalid handles.

---

## 4. Examples

### 4.1 TOML

```nrqba
import result;
import string;
import tomlsupport;

int function main() {
    let string_owned src = "[package]\nname = \"demo\"\nversion = \"0.1.0\"\n"
        + "deps = [{ path = \"../utils\" }]\n";
    let result.Result<tomlsupport.TomlDocument, tomlsupport.TomlError> parsed =
        tomlsupport.parse(src);
    switch (parsed) {
        case Result.Ok(tomlsupport.TomlDocument d): {
            var tomlsupport.TomlDocument doc = d;
            let int32 pkg = doc.get(doc.root(), "package");
            print(doc.as_string(doc.get(pkg, "name")));
            let string_owned out = tomlsupport.stringify(&doc);
            print(out);
        }
        case Result.Err(tomlsupport.TomlError e): {
            print(e.line);
            print(e.column);
            print(e.message);
            return 1;
        }
    }
    return 0;
}
```

### 4.2 TOML typed configuration and file loading

```nrqba
import list;
import result;
import tomlsupport;

int function main() {
    let result.Result<tomlsupport.TomlDocument, tomlsupport.TomlFileError> loaded =
        tomlsupport.load_file("altair.toml");
    switch (loaded) {
        case Result.Ok(tomlsupport.TomlDocument d): {
            var tomlsupport.TomlDocument doc = d;
            let tomlsupport.TomlSection root = tomlsupport.root_section(&doc);
            let result.Result<tomlsupport.TomlSection, tomlsupport.TomlDiagnostic> pkg_r =
                tomlsupport.require_table(&doc, &root, "package");
            switch (pkg_r) {
                case Result.Ok(tomlsupport.TomlSection pkg): {
                    let result.Result<string, tomlsupport.TomlDiagnostic> name_r =
                        tomlsupport.require_string(&doc, &pkg, "name");
                    switch (name_r) {
                        case Result.Ok(string name): { print(name); }
                        case Result.Err(tomlsupport.TomlDiagnostic diag): {
                            print(tomlsupport.format_diagnostic(&diag));
                            return 1;
                        }
                    }
                    let tomlsupport.TomlLookup<int64> port_l =
                        tomlsupport.optional_integer(&doc, &pkg, "port");
                    switch (port_l) {
                        case tomlsupport.TomlLookup.Found(int64 port): { print(port); }
                        case tomlsupport.TomlLookup.Missing: { print("no port"); }
                        case tomlsupport.TomlLookup.Invalid(tomlsupport.TomlDiagnostic diag): {
                            print(tomlsupport.format_diagnostic(&diag));
                        }
                    }
                }
                case Result.Err(tomlsupport.TomlDiagnostic diag): {
                    print(tomlsupport.format_diagnostic(&diag));
                    return 1;
                }
            }
        }
        case Result.Err(tomlsupport.TomlFileError error): {
            print(tomlsupport.file_error_kind_name(error.kind));
            print(tomlsupport.format_file_error(&error));
            return 1;
        }
    }
    return 0;
}
```

For string-based input, use `tomlsupport.parse` or `tomlsupport.parse_with_depth`
and match `TomlError`; typed helpers are the same as in the example above.
Manifest schema checks (`validate_allowed_keys`, `value_error`) remain in the
consumer, as shown in `tests/integration/positive/std_toml_file_altair` and
`examples/altair_toml_loader/`.

### 4.3 JSON

```nrqba
import json;
import result;

int function main() {
    let result.Result<json.JsonDocument, json.JsonError> parsed =
        json.parse("{\"id\":9007199254740993,\"ok\":true,\"items\":[\"a\",\"b\"]}");
    switch (parsed) {
        case Result.Ok(json.JsonDocument d): {
            var json.JsonDocument doc = d;
            let int32 root = doc.root();
            print(doc.as_int(doc.get(root, "id")));
            print(doc.len(doc.get(root, "items")));
            doc.object_remove(root, "ok");
            let string_owned compact = json.stringify(&doc);
            let string_owned pretty = json.stringify_pretty(&doc, 2 as int32);
            print(compact);
            print(pretty);
        }
        case Result.Err(json.JsonError e): {
            print(e.line);
            print(e.column);
            print(e.message);
            return 1;
        }
    }
    return 0;
}
```

---

## 5. Specification compatibility and limitations

### 5.1 TOML 1.0.0

Implemented and tested:

- All TOML 1.0.0 value forms, keys, dotted/quoted keys, comments, arrays,
  inline tables, standard tables, nested tables, arrays of tables, string
  escapes, multiline strings, numeric forms and the four date/time forms.
- Duplicate-key and table-definition rules listed in section 2.3.
- Line and byte-column error positions, depth limits and invalid UTF-8
  rejection.

Documented limits:

- TOML 1.1 extensions are not implemented.
- Fractional seconds beyond 9 digits are accepted and truncated to nanoseconds.
- Seconds must be 00–59, matching TOML 1.0.0; leap second `60` is rejected.
  No UTC normalization or timezone conversion is performed.
- Integer values are limited to signed 64-bit range.
- Typed access is schema-agnostic: required keys, allowed-key sets and
  semantic value ranges belong to the consumer (for example a manifest loader),
  not to the generic parser. `value_error` only constructs the diagnostic for a
  check the consumer already made; there is no declarative schema, default
  value or `serde`-style derivation layer.
- In the current compiler build, binding the direct `TomlSection` returns from
  `root_section`/`section` or the direct `TomlDiagnostic` return from
  `value_error` can leave one owned text slot live per binding due to aggregate
  return cleanup. `Result` and `TomlLookup` returns do not show this behavior;
  cleanup-sensitive code can construct the struct literal or receive it through
  `Result` instead. This is a compiler limitation outside the TOML module.
- `stringify` normalizes dotted-key and inline-table layout to standard tables;
  it does not preserve comments, whitespace, quoting style or exact numeric
  spelling. The logical TOML values round-trip.
- No streaming parser and no serializer error result from plain `stringify`
  beyond the documented U+FFFD replacement; use `try_stringify` for strict
  UTF-8 checking.
- File loading reads the whole file into memory and takes an explicit path;
  there is no streaming file loader, search-path probing, caching or implicit
  current-directory lookup in `tomlsupport`. Manifest validation and semantic
  cross-file checks belong to the consumer (see `examples/altair_toml_loader/`).

### 5.2 RFC 8259 JSON

Implemented and tested:

- All JSON value forms, object/array nesting, string escapes, `\uXXXX` and
  surrogate pairs, strict number grammar, valid UTF-8 input, trailing-content
  rejection, line/column errors, duplicate-key last-wins behavior, compact and
  pretty output, and exact 64-bit integers.

Documented limits:

- Integers outside signed 64-bit range and fractional numbers use IEEE-754
  `double`; precision beyond binary64 is not preserved.
- A syntactically valid number that overflows `double` becomes non-finite.
  Plain `stringify` writes `null`; `try_stringify` rejects it.
- Duplicate object keys keep the last value (there is no duplicate-key error in
  RFC 8259).
- Plain `stringify` replaces invalid UTF-8 with U+FFFD; use `try_stringify` for
  strict rejection.
- The escaped NUL character `\u0000` is rejected (see parsing notes); all
  other Unicode scalar values, including escaped control characters U+0001 to
  U+001F, are supported.
- No streaming parser, JSON Pointer, JSON Patch, schema validation or
  JSON-to-TOML conversion in this phase.

### 5.3 Cross-platform contract

Future non-Windows implementations must keep these public contracts:

- UTF-8 text input and output; invalid UTF-8 rejected on parse.
- The same supported value forms and specification limits.
- Deterministic insertion-order serialization and deterministic error reporting.
- 1-based line and byte-column positions; serializer errors at line/column 0.
- Configurable depth limits and strict `try_stringify` checks.
- Typed lookup distinguishes `Missing` from `Invalid` without coercion, reports
  diagnostics with key path, expected/actual type and source position, and
  preserves exact `int64` and date/time semantics.
- Document ownership by the returned value; borrowed string views valid only
  while the document lives.
- `parse_file` path and read errors reported as `JsonError` / `TomlError` with
  the platform filesystem code in the message. `tomlsupport.load_file` and
  `load_file_with_depth` distinguish `TOML_FILE_IO` from `TOML_FILE_PARSE`,
  preserve the explicit path and source position, and expose the same
  `TomlFileError` fields and formatting on every supported platform.

### 5.4 Windows notes

The modules contain no Win32 calls. `parse_file` uses the existing `fs` module,
which accepts UTF-8 paths and maps them to UTF-16 Win32 file APIs. Temp-file test
fixtures use `fs.create_temp_file` and remove their files. Windows CRLF input is
accepted by the TOML parser; serializers emit `\n`.

---

## 6. Validation and benchmark baseline

Integration fixtures:

- `tests/integration/positive/std_toml_api/` — all TOML types, builder API,
  `parse_file`, error positions and TOML round trip.
- `tests/integration/positive/std_toml_conformance/` — 82 valid/invalid syntax
  checks covering strings, numbers, dates, arrays, inline tables, table rules
  and depth limits.
- `tests/integration/positive/std_toml_altair_manifest/` — realistic package
  manifest with dependencies, dev-dependencies, build targets, profiles,
  platform tables and environment tables.
- `tests/integration/positive/std_json_api/` — all JSON values, exact 64-bit
  integers, Unicode/surrogates, file parsing, property removal, pretty output,
  non-finite handling, invalid input and depth limits.
- `tests/integration/positive/std_json_conformance/` — 68 RFC 8259 valid and
  invalid cases covering literals, strings, numeric grammar, containers,
  trailing content, comments and depth boundaries, including four object index
  and mutation cases (wide-object growth, duplicate-key order, mutation
  serialization and detached-node reuse).
- `tests/integration/positive/std_json_index_invariants/` — JSON object key
  index growth and rebuild, duplicate-key first-position/last-value rules,
  replacement, first/middle/last removal, detached-node reuse, sibling object
  isolation, serialization order, numeric boundary parsing and escape
  round-trips. Since `1.151-beta`, also removes most entries of a 2500-key
  object to exercise the shrink-to-floor rebuild, then checks retained lookups,
  entry order, later insertion and serialization.
- `tests/integration/positive/string_builder_append_range/` (`1.151-beta`):
  range-copy bounds/negative/non-positive-length behavior and builder growth
  across repeated range appends.
- `tests/integration/positive/std_json_mutation_positions/` — positional
  `at`/`key_at`/`value_at`, `entry_key` and `first_child_of`/`next_sibling_of`
  consistency after replacement, compaction and repeated removal, plus array
  positional and sibling walks and a serialize/parse round-trip.
- `tests/integration/positive/std_json_serialization_checked/` — checked
  serialization of valid mixed documents, `stringify_pretty` indentation
  chunks, non-finite number rejection and null fallback, invalid UTF-8 value
  and key rejection with plain-output sanitization, and invalid UTF-8 parse
  diagnostics.
- `tests/integration/positive/std_toml_serializer/` — deterministic TOML output
  for quoted and escaped keys, control strings, floats, special values,
  dates, arrays, inline tables, empty and nested tables, and nested arrays of
  tables, including idempotent reparse and `try_stringify`.
- `tests/integration/positive/std_serialization_utf8/` — invalid UTF-8 parse
  rejection, sanitization, `try_stringify` and control-character escapes.
- `tests/integration/positive/std_toml_typed_access/` — typed optional and
  required lookups for every value kind, missing-vs-invalid separation, exact
  `int64` minimum/maximum, no integer/float coercion, date/time flags and
  offsets, nested sections, array-of-tables traversal, strict allowed keys,
  consumer `value_error`, diagnostic formatting, builder-node `0:0` positions,
  and malformed/deep-input parser errors.
- `tests/integration/positive/std_toml_altair_typed/` — realistic Nirqoba-only
  `altair.toml` manifest consumed through the typed API: package metadata,
  version, toolchain, source include/exclude directories, two `[[target]]`
  entries, dependencies and dev-dependencies, dev/release profiles and
  environment tables, with strict keys at schema levels, dynamic dependency
  iteration, semantic range checks and a typed stringify round trip.
- `tests/integration/negative/std_toml_typed_diagnostics/` — exact
  missing/type/structure/unexpected/value diagnostics including key paths,
  line/column positions, expected/actual types and formatted text.
- `tests/memory_model/std_toml_typed_cleanup/` – eight parse/lookup/diagnostic
  rounds with `file.text_live_count()` returning to zero.
- `tests/integration/positive/std_toml_file_loading/` – `load_file` and
  `load_file_with_depth` success paths, UTF-8 paths, missing-file and directory
  `TOML_FILE_IO` classification, malformed-file `TOML_FILE_PARSE` positions,
  depth-limit errors, empty and large files, path preservation, formatting and
  the legacy `parse_file` wrapper.
- `tests/integration/positive/std_toml_file_altair/` – a generic Altair-shaped
  disk manifest loaded and validated through `tomlsupport.load_file`, with
  traversal of targets and dependencies; schema violations and malformed TOML
  produce source-positioned diagnostics, and missing files produce classified
  I/O errors.
- `tests/memory_model/std_toml_file_cleanup/` — repeated successful loads and
  every file-loading error path with `file.text_live_count()` returning to
  zero.
- `tests/integration/positive/altair_manifest_foundation/` — Nirqoba-only
  Altair configuration foundation: valid manifest with three targets and three
  dependencies, lexical manifest-relative path resolution, value-validation
  diagnostics for malformed manifests and missing-file I/O classification, with
  no warnings or errors.
- `tests/integration/positive/std_serialization_safety/` (`1.097-psi`) -
  JSON/TOML builder rejection of self-attachment, duplicate attachment and
  cycles; TOML dotted-key and table-header depth limits; and stringification
  of the resulting valid documents.
- `tests/integration/positive/std_toml_index_invariants/` (`1.097-psi`) -
  TOML key-index growth past the initial slot count, duplicate rejection,
  removal and reinsertion of the same node, `table_set` replacement, sibling
  table isolation and lookups after many removals.
- Module resolution fixtures: `tests/integration/projects/module_graph_dependencies/`
  (direct, transitive, diamond and repeated imports),
  `module_graph_missing_chain/` (missing transitive module with import chain),
  `module_graph_cycle_chain/` (three-module cycle with chain reporting),
  `module_mapping_conflict_loaded/` (mapping conflict against an already-loaded
  file), `tests/integration/negative/module_transitive_import_not_visible/`
  (imports stay module-scoped) and `tests/integration/positive/module_root_duplicate/`
  (duplicate root arguments resolve once).

Benchmarks: `benchmarks/serialization/` measures JSON and TOML parsing and
serialization over nested, numeric-heavy, string-heavy, realistic TOML
manifest and application-config documents, with fixed in-memory inputs and
separate timed phases. `benchmarks/toml_access/` parses one 2,508-byte project
manifest once, then times repeated typed lookups over every package, toolchain
and dependency entry (500 rounds), nested server/target/profile traversal
(300 rounds), and diagnostic construction plus formatting (500 rounds), each
with a validated checksum. `benchmarks/phase20_tooling/` measures repeated
disk `load_file` calls over a generated 8,962-byte manifest with 100
dependencies and 32 targets, missing and malformed file-error paths, and
compiler `check` wall time for a generated 34-file, 97-edge module graph with
repeated diamond imports and a compiled run. See the benchmark `README.md` and
`results.json` files for the measured machine-dependent baseline. Memory usage
is not measured by these benchmarks because there is no stable allocation
counter exposed for it; ownership and cleanup are covered by the existing unit,
integration and memory-model suites.

---

## 7. Remaining Altair dependencies

Altair itself is not modified by this phase. Micro-Phase 19 enabled
manifest-consumption through typed lookups, and Micro-Phase 20 adds canonical
`tomlsupport` file loading (`load_file` / `load_file_with_depth`) that
separates I/O from parse failures and preserves the explicit path and source
position. Micro-Phase 21 audits the existing `tomlsupport`, filesystem, path,
process and module APIs and adds the smallest useful Altair configuration
foundation on top of them: a Nirqoba-only manifest loader with deterministic
manifest-relative path resolution, value-validation diagnostics and multiple
target/dependency traversal, using unqualified imported symbols.

The new `tests/integration/positive/altair_manifest_foundation/` fixture loads
a valid manifest with three targets and three dependencies (version-only,
path-only with lexical resolution and `../std` normalization), prints resolved
`entry_path` and dependency paths, and then reports value-validation diagnostics
for an invalid manifest (unknown root key, version without a dot, invalid target
kind, empty entry, dependency lacking both version and path) plus a missing-file
I/O classification. `examples/altair_toml_loader/` computes
`manifest_dir = dirname(manifest_path)` and resolves declared entry and
dependency paths lexically against that directory without touching the
filesystem. `path.join` remains qualified there because `string.join` is also
imported.

The Nirqoba-only fixtures `std_toml_altair_typed` and `std_toml_file_altair`
continue to exercise package metadata, version, toolchain, source
include/exclude directories, targets, dependencies/dev-dependencies and
profiles. `examples/altair_toml_loader/` remains a standalone Nirqoba-only
example of a loader; it is not an Altair project model. Remaining outside this
phase are Altair's own project model, dependency resolution, build graph,
compiler invocation and the mapping from those typed values into Altair's
diagnostics.
