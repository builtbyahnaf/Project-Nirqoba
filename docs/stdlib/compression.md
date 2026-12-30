# Compression Foundations (`lib/std/compression.nrqba`)

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

`compression` is a pure-Nirqoba implementation of the compression primitives
used by the archive module and by application code. It has no external
compression library dependency. The bit reader, bit writer, Huffman decoders,
LZ77 encoder, CRC-32 and GZIP container logic are compiled into the program.

The module was added in V2 Micro-Phase 4 (release `1.011-beta`).

## Supported Formats

| Format | Direction | Scope |
|---|---|---|
| CRC-32 (IEEE 802.3) | one-shot and incremental | Reversed polynomial `0xEDB88320`, 8 shifts per byte, no global mutable table |
| Raw DEFLATE (RFC 1951) | decompression | Stored, fixed Huffman and dynamic Huffman blocks |
| Raw DEFLATE (RFC 1951) | compression | Greedy LZ77 with a 32 KiB single-slot hash table and fixed Huffman codes; automatically falls back to stored blocks when that is smaller |
| GZIP (RFC 1952) | decompression | One or more concatenated members, optional header fields (`FEXTRA`, `FNAME`, `FCOMMENT`, `FHCRC`), member CRC-32 and ISIZE verification |
| GZIP (RFC 1952) | compression | Deterministic single member with a 10-byte header (`MTIME=0`, `OS=255`), raw DEFLATE payload, CRC-32 and ISIZE |

GZIP is a container format. It is not encryption, authentication or a
signature scheme. See `docs/stdlib/archive.md` for how DEFLATE is used inside ZIP.

## Public API

### Constants

```nrqoba
public const int ERR_INVALID_ARGUMENT = 1;
public const int ERR_TRUNCATED = 2;
public const int ERR_MALFORMED = 3;
public const int ERR_CHECKSUM = 4;
public const int ERR_LIMIT = 5;
public const int ERR_IO = 6;
public const int64 DEFAULT_MAX_OUTPUT = 268435456;
```

`DEFAULT_MAX_OUTPUT` is 256 MiB. It caps the expanded size for `inflate` and
`gzip_decompress`.

### CRC-32

```nrqoba
var compression.Crc32 crc = compression.Crc32.create();
crc.reset();
crc.update_byte(49 as uint8);
crc.update(&bytes);
let uint32 sum = crc.finalize();
let uint32 whole = compression.crc32(&bytes);
```

| Member | Behavior |
|---|---|
| `Crc32.create() -> Crc32` | Creates a context with an empty stream; no heap allocation |
| `reset()` | Starts a new stream |
| `update_byte(uint8 value)` | Appends one byte |
| `update(borrow ptr list.List<uint8> data)` | Appends all bytes in the buffer |
| `finalize() -> uint32` | Returns the checksum of bytes added since creation or reset |
| `crc32(borrow ptr list.List<uint8> data) -> uint32` | One-shot checksum |

`Crc32` has no owned fields and needs no explicit cleanup.

### Raw DEFLATE

```nrqoba
let result.Result<list.List<uint8>, int> packed = compression.deflate(&input);
switch (packed) {
    case Result.Ok(list.List<uint8> bytes): {
        let result.Result<list.List<uint8>, int> back = compression.inflate(&bytes);
        // ...
    }
    case Result.Err(int code): { /* handle error */ }
}
```

| Function | Behavior |
|---|---|
| `inflate(input)` | Decompresses one raw DEFLATE stream with the default 256 MiB output limit |
| `inflate_with_limit(input, max_output_bytes)` | Same with an explicit output byte limit; negative limit returns `ERR_INVALID_ARGUMENT` |
| `deflate(input)` | Compresses one raw DEFLATE stream; output is an owned byte list |

The decoder accepts stored, fixed-Huffman and dynamic-Huffman blocks and
verifies that the stream ends cleanly. Truncated input returns `ERR_TRUNCATED`;
invalid block types, malformed Huffman trees, bad back-references and trailing
garbage return `ERR_MALFORMED`. `inflate` and `inflate_with_limit` require the
complete input to be consumed: since `1.097-psi`, trailing bytes after the
final DEFLATE block are rejected with `ERR_MALFORMED` instead of being ignored.
Exceeding the output limit returns `ERR_LIMIT` and releases the partial output.

The encoder uses greedy LZ77 matches of 3 to 258 bytes with a 32 KiB distance
window and a single-slot hash table. It emits fixed Huffman codes when the
result is smaller than a stored-block encoding; otherwise it emits stored
blocks. The compressor is intentionally simple and deterministic. It does not
build dynamic Huffman trees.

### GZIP containers

```nrqoba
let result.Result<list.List<uint8>, int> gz = compression.gzip_compress(&input);
let result.Result<list.List<uint8>, int> plain = compression.gzip_decompress_with_limit(&gz, 1048576);
```

| Function | Behavior |
|---|---|
| `gzip_compress(input)` | Returns a deterministic GZIP member with `MTIME=0` and `OS=255` |
| `gzip_decompress(input)` | Decompresses one or more members with the default 256 MiB total output limit |
| `gzip_decompress_with_limit(input, max_output_bytes)` | Same with an explicit total output limit |
| `gzip_compress_file(source_path, destination_path)` | Streaming file compression with a 64 KiB chunk size |
| `gzip_compress_file_with_buffer(source_path, destination_path, chunk_size)` | Streaming file compression with a caller-selected chunk size; values below 1 return `ERR_INVALID_ARGUMENT` |
| `gzip_decompress_file(source_path, destination_path)` | Decompresses a file using the default output limit |
| `gzip_decompress_file_with_limit(source_path, destination_path, max_output_bytes)` | Same with an explicit output limit |

`gzip_decompress` validates each member header, skips or verifies optional
fields, rejects reserved flag bits and non-DEFLATE methods, verifies CRC-32 and
ISIZE for every member, and rejects trailing garbage.

`gzip_compress_file_with_buffer` reads bounded chunks and writes one GZIP member
per chunk into the destination file. Peak memory is bounded by one chunk plus
its compressed member. The result is a standard concatenated GZIP stream that
this module and common GZIP tools read. An empty source produces one complete
empty GZIP member rather than a 0-byte file (`1.098-psi`). `gzip_decompress_file`
reads the compressed file into memory and writes the expanded output in one
call; it is not a streaming decompressor.

Since `1.151-beta`, `gzip_compress_file_with_buffer` checks identity on the
opened destination handle rather than on a path that could be swapped between
check and open. It first rejects a lexical alias (separator, `.`/`..`, and ASCII
case variants), then opens the destination with `open_read() | open_write() |
open_create()` and **no truncate**, opens the source, and compares the two open
handles through `File.same_file` (`nrq_fs_file_same`: volume serial plus file
index on Windows, `st_dev` plus `st_ino` on POSIX). If the handles match, the
function closes both handles and returns `ERR_INVALID_ARGUMENT` without
truncating or modifying the destination. Only after the handles are proven
distinct does it truncate the accepted destination handle with
`File.truncate(0)` / `nrq_fs_file_truncate` and start writing. The lexical check
still catches a same-path spelling when one or both files do not exist yet (and
runs on every platform, so ASCII case variants are conservatively refused on
case-sensitive filesystems too). The opened-handle comparison removes the
path identity-check/open TOCTOU window for an already-existing destination;
the source path is still opened after the destination and normal open errors
are reported as `ERR_IO`.

Since `1.098-psi`, `gzip_decompress_file_with_limit` requires the count returned
by `fs.write_bytes` to equal the expanded output length and returns `ERR_IO` on
a mismatch. The runtime contract makes that check meaningful: `write_bytes`
returns `Ok(input_len)` only after the runtime reports that every byte was
written and the handle closed successfully, so a short write or close failure
surfaces as an error rather than `Ok(count)`. Destination contents are still
replaced only after a successful expansion; failures preserve the prior
destination when the file could not be opened or written.

### Error codes

| Code | Name | Meaning |
|---:|---|---|
| 1 | `ERR_INVALID_ARGUMENT` | Invalid argument or unsupported parameter |
| 2 | `ERR_TRUNCATED` | Input ended before a complete stream or header |
| 3 | `ERR_MALFORMED` | Malformed DEFLATE stream or GZIP header |
| 4 | `ERR_CHECKSUM` | CRC-32 or GZIP FHCRC verification failed |
| 5 | `ERR_LIMIT` | Configured output limit exceeded |
| 6 | `ERR_IO` | File open, read or write failed in a file helper |

## Ownership and Cleanup

- Every function takes borrowed input (`borrow ptr list.List<uint8>` or borrowed
  paths) and returns a new owned `list.List<uint8>` on success. Callers own the
  returned list and release it with normal CDMM scope cleanup.
- `Crc32` has no owned resources.
- File helpers open and close every file handle on both success and failure
  paths. They do not retain references to caller buffers.
- On error, partially built output lists are released by their local scope.

## Limits and Security Notes

- Output expansion is bounded by `DEFAULT_MAX_OUTPUT` or the explicit limit.
  `inflate` and `gzip_decompress` stop before allocating past the limit.
- The decoder validates lengths, distances, tree shapes and member sizes. It
  does not trust header fields.
- GZIP ISIZE is checked against the expanded size of each member.
- `gzip_compress_file_with_buffer` is bounded in memory, but
  `gzip_decompress_file` loads the compressed input and expanded output into
  memory. Use `gzip_decompress_with_limit` when decompressing untrusted data.
- No encryption, digital signature, password handling or authentication is
  provided.
- The encoder is a portable baseline. It does not claim a specific compression
  ratio or speed compared with native libraries.

### CRC-32 performance note (`1.097-psi`)

Two table-driven CRC-32 variants were measured on Windows x64
`RelWithDebInfo`: a module-level 256-entry `const` table was roughly six times
slower than the bitwise loop (each lookup copies/indexes a constant aggregate),
and a per-call local table showed no consistent win over bitwise shifts across
paired benchmark sessions on a noisy shared host. Both were reverted; the
bitwise 8-shifts-per-byte loop is retained and remains the documented
implementation.

## Tests and Benchmarks

- `tests/integration/positive/std_compression_crc32`
- `tests/integration/positive/std_compression_deflate`
- `tests/integration/positive/std_compression_inflate` (since `1.097-psi` also
  checks that trailing bytes after a complete stream, including with an
  explicit output limit, return `ERR_MALFORMED`)
- `tests/integration/positive/std_compression_gzip` (Python-generated fixtures,
  including multiple members, optional fields, bad CRC, bad method, truncated
  data)
- `tests/integration/positive/std_compression_stream` (Python `gzip.decompress`
  verification of streaming output)
- `tests/integration/positive/std_compression_gzip_file` (`1.098-psi`): file
  helper round trips, empty payload/source, same-path rejection with source
  preservation, exact/below/zero/negative output limits, destination
  preservation on failure, malformed/missing input, write failures and
  cleanup.
- `tests/integration/positive/std_compression_gzip_same_path_alias` (Windows):
  extended-length `\\?\` and trailing-dot spellings of the source are rejected
  with `ERR_INVALID_ARGUMENT` and the source is preserved; path-level
  `fs.same_file` recognises the alias, reports `Err` for a missing path, and
  cleanup succeeds. Unit test
  `FsStreamRuntimeTest.HandleIdentityDetectsHardLinksAndDistinctFiles` covers
  the opened-handle identity check directly, including a hard link, and
  `HandleTruncateResizesAndPreservesOffset` covers handle truncation.
- `tests/integration/positive/std_fs_handle_identity_truncate/` (`1.151-beta`):
  `File.same_file` and `File.truncate` surface API for distinct files, hard
  links, closed handles, shrinking, growing, zero-length truncation and
  read-only denial.
- `tests/integration/positive/std_compression_gzip_truncate_existing/`
  (`1.151-beta`): compressing over an existing destination replaces it exactly
  (including shrinking a previously longer file), while a same-file alias is
  rejected with the original bytes preserved.
- `tests/memory_model/std_compression_cleanup` (repeated deflate, inflate, GZIP
  compress and decompress cycles; live owned text must return to zero)
- `benchmarks/archive_compression/` records reproducible throughput, compressed
  sizes and streaming file compression timings. See its README for the recorded
  baseline.
