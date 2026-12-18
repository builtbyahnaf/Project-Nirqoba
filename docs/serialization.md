# Serialization and Data Interchange

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

This guide documents the TOML 1.0.0 and RFC 8259 JSON modules added for
Nirqoba V2 Micro-Phase 2. Both modules are stored in `lib/std/`:

- `lib/std/toml.nrqba` — `import toml;`
- `lib/std/json.nrqba` — `import json;`

Both are written in Nirqoba and use flat node-pool documents owned by CDMM.
No public API exposes Windows or runtime details. `Nirqoba.toml` parsing by
the compiler is separate; this phase does not change the compiler or runtime.

---

## 1. Shared design

### 1.1 Structured values

Both modules represent a document as a pool of nodes identified by `int32`
handles. Each node has a kind, an owned string slot, numeric slots, and links to
its first child and next sibling. Tables and arrays therefore have no recursive
value layout in the language, and a document releases every owned string and
backing list deterministically when its scope ends.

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
`json` or `toml` directly.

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
  arrays and objects in JSON.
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
  `toml.text_of(...)` return borrowed views into the document. Do not use a view
  after the document is dropped.
- `toml.stringify`, `json.stringify`, `json.stringify_pretty`,
  `json.stringify_node` and `toml.try_stringify` return a newly owned
  `string_owned` (or a `Result` containing one). Release it with normal scope
  rules.
- Builder functions copy a string value into the pool. Reusing or copying a
  node handle inside the same document does not copy the node.
- Errors own their message string; dropping the error releases it.

---

## 2. TOML module (`import toml;`)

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
- `parse_file(path)`: reads a UTF-8 file through `fs.read_text` and parses it.
  A read failure returns `Err` at line 1, column 1 with the filesystem error
  code in the message.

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
  existed.
- `array_push` appends a child node to an array (ordinary or array of tables).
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
  that fits in `int64` is stored exactly as an integer node. Other numbers are
  stored as `double`; if a value overflows to infinity it becomes a non-finite
  number node (see serialization below).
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
  `\r`, `\t`, and other controls as `\u00XX`). Valid UTF-8 is emitted directly.
- RFC 8259 has no NaN or Infinity. Plain serialization emits `null` for a
  non-finite number so output stays valid JSON. `try_stringify` rejects a
  non-finite number with `Err` at line 0, column 0.
- Plain serialization replaces invalid UTF-8 bytes in strings and keys with
  U+FFFD. `try_stringify` rejects invalid strings or keys with `Err` at line 0,
  column 0. Use `try_stringify` when the input must be valid without silent
  replacement.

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
- `get`/`has_key` look up object properties. `at` indexes array elements or
  object entries by insertion order; `key_at` returns an entry key and
  `value_at` is an alias of `at`. `first_child_of`/`next_sibling_of` iterate
  containers in order.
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
import toml;

int function main() {
    let string_owned src = "[package]\nname = \"demo\"\nversion = \"0.1.0\"\n"
        + "deps = [{ path = \"../utils\" }]\n";
    let result.Result<toml.TomlDocument, toml.TomlError> parsed = toml.parse(src);
    switch (parsed) {
        case Result.Ok(toml.TomlDocument d): {
            var toml.TomlDocument doc = d;
            let int32 pkg = doc.get(doc.root(), "package");
            print(doc.as_string(doc.get(pkg, "name")));
            let string_owned out = toml.stringify(&doc);
            print(out);
        }
        case Result.Err(toml.TomlError e): {
            print(e.line);
            print(e.column);
            print(e.message);
            return 1;
        }
    }
    return 0;
}
```

### 4.2 JSON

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
- `stringify` normalizes dotted-key and inline-table layout to standard tables;
  it does not preserve comments, whitespace, quoting style or exact numeric
  spelling. The logical TOML values round-trip.
- No streaming parser and no serializer error result from plain `stringify`
  beyond the documented U+FFFD replacement; use `try_stringify` for strict
  UTF-8 checking.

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
- Document ownership by the returned value; borrowed string views valid only
  while the document lives.
- `parse_file` path and read errors reported as `JsonError` / `TomlError` with
  the platform filesystem code in the message.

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
- `tests/integration/positive/std_json_conformance/` — 64 RFC 8259 valid and
  invalid cases covering literals, strings, numeric grammar, containers,
  trailing content, comments and depth boundaries.
- `tests/integration/positive/std_toml_serializer/` — deterministic TOML output
  for quoted and escaped keys, control strings, floats, special values,
  dates, arrays, inline tables, empty and nested tables, and nested arrays of
  tables, including idempotent reparse and `try_stringify`.
- `tests/integration/positive/std_serialization_utf8/` — invalid UTF-8 parse
  rejection, sanitization, `try_stringify` and control-character escapes.

Benchmarks: `benchmarks/serialization/` measures JSON and TOML parsing and
serialization over nested, numeric-heavy, string-heavy, realistic TOML
manifest and application-config documents, with fixed in-memory inputs and
separate timed phases. See its `README.md` and
`results.json` for the measured machine-dependent baseline and checksums.
Memory usage is not measured by this benchmark because there is no stable
allocation counter exposed for it; ownership and cleanup are covered by the
existing unit, integration and memory-model suites.

---

## 7. Remaining Altair dependencies

Altair itself is not part of this phase. The TOML module now covers the value
forms a project manifest needs: package metadata, nested tables, inline
dependencies, dev dependencies, build target arrays of tables, profiles,
platform-specific tables and environment tables. `parse_file` can load a
manifest from disk. Work that remains outside this phase includes Altair's
project model, dependency resolution, build graph, compiler invocation and
diagnostics built on top of these values.
