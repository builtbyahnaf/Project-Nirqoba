# Archive Foundations (`lib/std/archive.nrqba`)

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

`archive` provides pure-Nirqoba archive creation, inspection, entry reading and
defensive extraction for ZIP and POSIX ustar TAR containers. It uses the
pure-Nirqoba CRC-32 and DEFLATE implementation in `lib/std/compression.nrqba`.
It has no external zip, tar or compression library dependency.

The module was added in V2 Micro-Phase 4 (release `1.011-beta`).

## Format Selection

| Format | Support | Reason |
|---|---|---|
| ZIP | Create, list, read entries, extract | Practical package format; supports per-entry DEFLATE and stored methods, central-directory metadata, data-descriptor entries and random-access reading |
| TAR | Create, list, read entries, extract | Simple POSIX ustar container; no compression itself; useful for source/package payloads and deterministic archives |
| GZIP | Supported by `compression`; not wrapped as an archive format | GZIP is a single-stream compression container, not a multi-entry archive. It composes with TAR when compressed tarballs are needed |

Supported ZIP subset:

- Stored (`0`) and DEFLATE (`8`) compression methods.
- Local headers, central directory and end-of-central-directory record.
- Data-descriptor entries (general-purpose flag bit 3); sizes and CRC are read
  from the central directory and local headers are cross-checked.
- UTF-8 names, directories, file metadata (size, compressed size, CRC-32,
  method, kind, modified time).
- ZIP64, multi-disk archives, encryption, patched data and other compression
  methods are rejected as unsupported.

Supported TAR subset:

- POSIX ustar headers with prefix/name splitting and header checksum
  verification against unsigned and signed historical sums.
- Regular files and directories; symlink, hard-link and other type flags are
  reported as unsafe entry kinds and refused by extraction.
- Writer emits ustar headers only. Names that cannot fit the 100-byte name and
  155-byte prefix fields return `ERR_UNSUPPORTED`.
- GNU/PAX extension records are not interpreted as names; they are parsed as
  opaque entries and refused by extraction rather than followed.

TAR has no stored per-entry checksum. `ArchiveEntry.crc32` for TAR entries is
computed over the payload during parsing so callers and extraction can verify
it.

## Public API

### Constants

```nrqoba
public const int ERR_INVALID_ARGUMENT = 1;
public const int ERR_UNSUPPORTED = 2;
public const int ERR_MALFORMED = 3;
public const int ERR_TRUNCATED = 4;
public const int ERR_UNSAFE_PATH = 5;
public const int ERR_UNSAFE_ENTRY = 6;
public const int ERR_LIMIT = 7;
public const int ERR_CHECKSUM = 8;
public const int ERR_EXISTS = 9;
public const int ERR_IO = 10;
public const int ERR_NOT_FOUND = 11;
// 12: an interrupted extraction journal must be recovered first
public const int ERR_RECOVERY_REQUIRED = 12;

public const int FORMAT_UNKNOWN = 0;
public const int FORMAT_ZIP = 1;
public const int FORMAT_TAR = 2;

public const int METHOD_STORED = 0;
public const int METHOD_DEFLATE = 8;
public const int METHOD_AUTO = -1;

public const int ENTRY_FILE = 0;
public const int ENTRY_DIRECTORY = 1;
public const int ENTRY_SYMLINK = 2;
public const int ENTRY_OTHER = 3;

public const int64 DEFAULT_MAX_ENTRIES = 4096;
public const int64 DEFAULT_MAX_ENTRY_SIZE = 268435456;
public const int64 DEFAULT_MAX_TOTAL_SIZE = 536870912;
public const int64 DEFAULT_MAX_COMPRESSION_RATIO = 1000;
```

### Data structures

```nrqoba
public struct ArchiveEntry {
    public string_owned name;
    public int64 size;
    public int64 compressed_size;
    public uint32 crc32;
    public int method;
    public int kind;
    public int64 modified_time;
}

public struct ArchiveInfo {
    public int format_kind;
    public list.List<ArchiveEntry> entries;
}

public struct ExtractOptions {
    public bool overwrite;
    public int64 max_entries;
    public int64 max_entry_size;
    public int64 max_total_size;
    public int64 max_compression_ratio;
}

public ExtractOptions function default_extract_options() {
    return ExtractOptions {
        overwrite: false,
        max_entries: DEFAULT_MAX_ENTRIES,
        max_entry_size: DEFAULT_MAX_ENTRY_SIZE,
        max_total_size: DEFAULT_MAX_TOTAL_SIZE,
        max_compression_ratio: DEFAULT_MAX_COMPRESSION_RATIO
    };
}

public struct RecoveryReport {
    public int removed_files;
    public int restored_files;
    public int removed_dirs;
    public int removed_backups;
    public bool root_removed;
    public bool complete;
}
```

### Name validation

| Function | Behavior |
|---|---|
| `canonical_entry_name(string raw) -> Result<string_owned, int>` | Validates and canonicalizes an entry name to a relative `/`-separated path without a trailing slash; unsafe names return `ERR_UNSAFE_PATH` |
| `is_safe_entry_name(string raw) -> bool` | Convenience wrapper returning true when canonicalization succeeds |

Rejected names include empty names, NUL/control bytes, invalid UTF-8, leading
`/` or `\`, UNC prefixes, drive-letter prefixes (`C:`), colons anywhere,
Windows-illegal characters (`<`, `>`, `"`, `|`, `?`, `*`), `..` components,
components ending in a dot or space, and Windows reserved device names (`CON`,
`PRN`, `AUX`, `NUL`, `COM1`-`COM9`, `LPT1`-`LPT9`, with or without extension,
case-insensitive). `.` components and duplicate separators are removed.

### ArchiveWriter

```nrqoba
var archive.ArchiveWriter writer = archive.ArchiveWriter.create_zip();
let added = writer.add_file("docs/readme.txt", &bytes);
let result.Result<bool, int> written = writer.write_to_file("package.zip");
```

| Function | Behavior |
|---|---|
| `create_zip() -> ArchiveWriter` | Creates an empty ZIP writer |
| `create_tar() -> ArchiveWriter` | Creates an empty TAR writer |
| `format() -> int` | Returns `FORMAT_ZIP` or `FORMAT_TAR` |
| `entry_count() -> int` | Number of entries added |
| `exists(string name) -> bool` | Case-insensitive (ASCII) membership test; invalid names answer false |
| `add_directory(string name)` | Adds an empty directory entry at time 0 |
| `add_directory_with_time(string name, int64 modified_time)` | Adds a directory entry with Unix-seconds metadata |
| `add_file(string name, borrow ptr list.List<uint8> data)` | Adds a file with automatic method selection |
| `add_file_with_time(name, data, modified_time)` | Same with metadata |
| `add_file_with_options(name, data, modified_time, preferred_method)` | `METHOD_AUTO`, `METHOD_STORED`, or `METHOD_DEFLATE` (ZIP only; TAR returns `ERR_UNSUPPORTED` for DEFLATE) |
| `add_file_from_path(archive_name, source_path)` | Reads a filesystem file and adds it; missing source returns `ERR_NOT_FOUND` |
| `add_fs_file(archive_name, source_path)` | Reads a file and records its modification time (milliseconds converted to Unix seconds) |
| `to_bytes() -> Result<list.List<uint8>, int>` | Serializes the archive; the writer stays usable |
| `write_to_file(string path)` | Writes the archive, replacing an existing file |
| `write_new_file(string path)` | Writes only when the path does not exist; the check and write are separate filesystem calls |

`METHOD_AUTO` uses DEFLATE when it makes the ZIP entry smaller and stored
otherwise. TAR always stores payloads uncompressed. Entry names are
canonicalized when added; duplicate names are rejected case-insensitively with
`ERR_EXISTS`. Payload bytes are copied into the writer's pool, so callers may
release their buffers immediately after adding an entry.

### ArchiveReader

```nrqoba
let result.Result<archive.ArchiveReader, int> opened = archive.open_archive("package.zip");
switch (opened) {
    case Result.Ok(archive.ArchiveReader reader): {
        print(reader.entry_count());
        let bytes = reader.read_entry(0, 1048576);
    }
    case Result.Err(int code): { /* handle error */ }
}
```

| Function | Behavior |
|---|---|
| `ArchiveReader.open(string path) -> Result<ArchiveReader, int>` | Reads and parses a ZIP or TAR file; missing path is `ERR_NOT_FOUND` |
| `ArchiveReader.from_bytes(borrow ptr list.List<uint8> data) -> Result<ArchiveReader, int>` | Parses archive bytes from memory; the reader owns a copy |
| `create(fmt, raw_bytes, entry_list, offsets, method_list) -> ArchiveReader` | Low-level constructor for already-parsed data |
| `format() -> int` | Returns `FORMAT_ZIP` or `FORMAT_TAR` |
| `entry_count() -> int` | Number of entries |
| `entry_at(int index) -> Result<ArchiveEntry, int>` | Returns an owned metadata copy; invalid index is `ERR_INVALID_ARGUMENT` |
| `names() -> list.List<string_owned>` | Returns copied entry names |
| `contains(string name) -> bool` | Trailing `/` and `\` are ignored on both sides; directory names can be tested with or without a trailing slash |
| `info() -> ArchiveInfo` | Returns an owned metadata snapshot |
| `read_entry(int index, int64 max_output) -> Result<list.List<uint8>, int>` | Returns the expanded bytes of one file entry after size and CRC-32 verification; `max_output <= 0` uses the default 256 MiB limit |
| `extract_to(string destination, ExtractOptions options) -> Result<bool, int>` | Extracts all entries into a destination directory |

### Free functions

| Function | Behavior |
|---|---|
| `open_archive(path)` | Same as `ArchiveReader.open` |
| `open_archive_bytes(data)` | Same as `ArchiveReader.from_bytes` |
| `list_archive_bytes(data)` | Returns owned `ArchiveInfo` from memory |
| `list_archive_file(path)` | Returns owned `ArchiveInfo` from a file; missing file is `ERR_NOT_FOUND` |
| `extract_archive_bytes(data, destination, options)` | Lists and extracts archive bytes |
| `extract_archive_file(archive_path, destination, options)` | Opens and extracts an archive file |
| `recover_extraction(destination) -> Result<RecoveryReport, int>` | Explicitly recovers an interrupted extraction from `<destination>/nrqba_archive_backup/journal.txt`; missing journal is `ERR_NOT_FOUND` |

### Errors

| Code | Name | Meaning |
|---:|---|---|
| 1 | `ERR_INVALID_ARGUMENT` | Invalid argument, name shape or options |
| 2 | `ERR_UNSUPPORTED` | Unsupported format feature, method, encryption or TAR deflate request |
| 3 | `ERR_MALFORMED` | Invalid structure, duplicate/colliding entries, bad TAR checksum or local/central mismatch |
| 4 | `ERR_TRUNCATED` | Archive or entry ended early |
| 5 | `ERR_UNSAFE_PATH` | Unsafe entry name, unsafe destination or reparse-point path |
| 6 | `ERR_UNSAFE_ENTRY` | Symlink, hard link, special entry or directory payload |
| 7 | `ERR_LIMIT` | Entry count, entry size, total size or compression ratio limit exceeded |
| 8 | `ERR_CHECKSUM` | ZIP CRC-32 or TAR computed checksum mismatch |
| 9 | `ERR_EXISTS` | Destination entry or archive name already exists, overwrite is disabled, or an overwrite target aliases an on-disk name through non-ASCII case folding |
| 10 | `ERR_IO` | Filesystem open, read, write, metadata, backup or rollback-cleanup failure; readonly target |
| 11 | `ERR_NOT_FOUND` | Input archive or source path does not exist |
| 12 | `ERR_RECOVERY_REQUIRED` | A destination holds an unrecovered extraction journal; call `recover_extraction` first |

## Extraction Safety and Behavior

Extraction has two phases. Preflight runs before any directory or file is
created:

1. Options are validated; negative limits return `ERR_INVALID_ARGUMENT`.
2. Destination and existing path prefixes are checked. A destination file (not
   directory), a destination reparse point, or a reparse point in any existing
   prefix returns `ERR_UNSAFE_PATH`/`ERR_IO`.
3. Entry count, per-entry size, total expanded size and compression ratio are
   checked against `ExtractOptions`. Since `1.097-psi`, the ratio check is exact:
   the floor quotient and remainder are computed so an entry is rejected when
   `size > compressed_size * max_compression_ratio` (any fractional amount above
   the limit is rejected), without overflow.
4. Every entry kind must be a regular file or directory; symlinks, hard links
   and other kinds return `ERR_UNSAFE_ENTRY`.
5. Every entry name is canonicalized; traversal, absolute, drive, UNC, reserved
   device and other unsafe names return `ERR_UNSAFE_PATH`.
6. Duplicate names (ASCII case-insensitive) and file/directory prefix conflicts
   return `ERR_MALFORMED`. Because Windows filesystems fold some non-ASCII names
   that preflight does not fold, extraction rechecks each newly created target;
   a collision such as `Ä.txt`/`ä.txt` returns `ERR_EXISTS` and rolls back
   instead of overwriting the earlier entry (`1.097-psi`).
7. Existing target conflicts follow `options.overwrite`: existing directories
   are reused, existing files fail with `ERR_EXISTS` unless overwrite is true,
   and readonly targets fail with `ERR_IO`. Existing path prefixes that are
   reparse points fail with `ERR_UNSAFE_PATH`. For every existing file that
   would be overwritten (`overwrite=true`), preflight also checks each existing
   path component against the parent directory listing: a component must match
   the on-disk spelling byte-for-byte or differ only by ASCII case. A non-ASCII
   alias returns `ERR_EXISTS` before any output is written, so two entries
   cannot replace the same pre-existing file under `overwrite=true`. An archive
   entry such as `ädir/file.txt` triggers this rejection only when its target
   directory or file already exists on disk under the differently cased name
   (for example an existing `Ädir`); fresh paths with no existing component
   are unaffected by this check, and non-existing non-ASCII duplicate targets
   are still caught at the exclusive-create recheck/rollback. This check needs
   directory-listing permission (`fs.list_dir`) on the destination and existing
   parent directories; a listing failure returns `ERR_IO`. Under
   `overwrite=true`, an existing file target whose filesystem link count is
   greater than one is refused with `ERR_UNSAFE_PATH` before any output is
   written, because truncating it would modify every hard-linked alias.
8. For every file entry, its declared size and CRC-32 are verified before any
   output is created. Stored payloads are checked in place inside the archive
   buffer; deflate payloads are bounded-inflated and checksummed. TAR entries
   also verify the checksum computed during parse.

Only after preflight succeeds does extraction create the destination root
(if missing), create parent directories, and write files. Since `1.098-psi`,
every created directory and file target is opened through the secure filesystem
layer (`fs.open_secure()`): the runtime pins the destination root and every
strict ancestor directory with `FILE_FLAG_OPEN_REPARSE_POINT` handles without
delete sharing, validates each opened directory is not a reparse point, and
opens the final target with `FILE_FLAG_OPEN_REPARSE_POINT` plus a post-open
attribute check. New file targets use exclusive creation (`CREATE_NEW`), so a
concurrent replace or reparse-point swap cannot redirect the write; an ancestor
or target reparse point fails with Win32 error `1921`
(`ERROR_CANT_RESOLVE_FILENAME`) mapped to `ERR_UNSAFE_PATH`. There is no
check-then-open window on the validated path components once the secure open
begins. A newly created target file is recorded for rollback only after the
exclusive open succeeds, so a create failure or partial write of a new entry is
removed. Before a pre-existing file is truncated under `overwrite`, its bytes
are streamed in bounded 64 KiB chunks into a destination-local backup under
`<destination>/nrqba_archive_backup/`; backup failures return `ERR_IO`
without modifying the target. The backup directory is reserved: preflight
rejects any archive entry named `nrqba_archive_backup` or under it with
`ERR_UNSAFE_PATH`, so archive paths cannot overwrite or replace backups. An
existing reserved directory must be a real directory (reparse points are
refused), and the source and backup handles are opened once with secure path
handling; the backup is created exclusively as `backup_<n>.tmp` (the next index
is tried when an old backup already occupies that name) and receives every byte
through that same open handle rather than being closed and reopened.

Before any target is created, truncated or replaced, extraction writes the
complete planned operation list to
`<destination>/nrqba_archive_backup/journal.txt` and flushes it. The header is
`nrqba-extract-journal-v1`; `R` records whether the destination root existed,
`D` records planned directories and whether each existed, and `F` records file
targets with the reserved `backup_<n>.tmp` leaf for an overwritten target.
After a backup is fully written, a flushed `K` line (`K<TAB>leaf<TAB>size<TAB>crc`)
confirms its exact size and CRC-32. Only a confirmed backup authorizes
truncating the existing target. If a journal is already present, extraction
returns `ERR_RECOVERY_REQUIRED` without touching output.

If a later directory or file write fails, newly created files and directories
are removed in reverse order and every replaced file is restored from its
backup with a bounded secure copy. Backups and the reserved directory are
removed after a successful extraction; the journal is removed first as the
success commit point, and any failure to remove it returns `ERR_IO` while
keeping backups in place. Any removal, restore or backup-cleanup failure makes
extraction return `ERR_IO` instead of leaving cleanup failures silent. A failed
backup copy or open-failure cleanup removes its backup and attempts to remove
the reserved directory; if removal fails, the leftover stays at the known
`<destination>/nrqba_archive_backup/` path. A failed restore or failed rollback
leaves the journal and backups there for explicit recovery, and backup-cleanup
failure after a successful extraction returns `ERR_IO` while the extracted
files remain.

### Interrupted-extraction recovery

`recover_extraction(destination)` is the explicit cooperative recovery path for
an extraction interrupted after journal creation (for example by process
termination, a failed rollback, or power loss). It never runs implicitly.
Callers must first quiesce other writers to the destination.

Validation is strict: the journal header, record kinds, tab structure,
confirmed-backup values, duplicate targets and backup leaves, reserved backup
names, and canonical relative targets are checked. Traversal, absolute paths,
non-canonical names, duplicate (ASCII case-insensitive) directories or files,
malformed confirmation lines, unknown records and truncated lines return
`ERR_MALFORMED` without touching targets. A reparse-point journal, backup root
or target returns `ERR_UNSAFE_PATH`; a missing journal returns `ERR_NOT_FOUND`;
journals larger than 8 MiB return `ERR_LIMIT`.

Recovery then processes the plan in reverse order: planned created files are
removed when still present; confirmed overwritten targets are restored only
after the backup file's recorded size and CRC-32 are verified; unconfirmed
overwritten targets are left untouched because the protocol never truncates
before confirmation; planned created directories are removed. Once all actions
succeed, the journal is removed first as the commit point, then backups and the
backup root, and finally the destination root when `R` recorded that extraction
created it. `RecoveryReport.complete` is true only when every action and cleanup
succeeded; `root_removed` reports whether the created destination root was
removed. On any partial failure the journal is retained so recovery can be
retried, targets whose pre-image cannot be authenticated are left untouched,
and the report counts only completed actions.

### Security protections

- Path traversal: `..` in any position, including backslash variants, is
  refused.
- Absolute paths, Unix `/`, Windows `\`, UNC `\\server\share`, drive-letter
  prefixes and colons are refused.
- Windows device names, illegal characters, trailing dots/spaces and control
  bytes are refused.
- Archive symlinks/hard links/special entries are refused, even when a valid
  entry precedes them.
- Directory reparse points (junctions and symlinks) in the destination or in an
  existing path prefix are detected through filesystem attributes during
  preflight and again by the handle-anchored secure traversal when the target is
  created or opened; either check refuses them with `ERR_UNSAFE_PATH`.
- Decompression bombs are bounded by entry count, per-entry size, total size and
  expanded/stored ratio limits.
- Entry boundaries and sizes are checked against the archive byte length, and
  local headers are cross-checked with central-directory metadata.
- Studio/other format limitations: ZIP64, multi-disk archives, encryption, data
  encryption, non-0/8 methods, TAR GNU/PAX long names, TAR links and preserving
  POSIX permissions/ownership/timestamps are not supported.

### Known limitations

- The archive reader holds the whole archive in memory. Archive entry reading
  and extraction decode each entry into a bounded in-memory buffer.
- Deflate entries are inflated during extraction preflight and again when
  written, so a valid deflate payload is decoded twice. This keeps the
  preflight-before-any-write guarantee without caching decoded payloads in
  memory. Stored payloads are verified in place during preflight and copied
  only when written.
- Secure extraction relies on Windows handle-anchored traversal (`1.098-psi`);
  the path-component validation and exclusive target open no longer use
  separate check-then-open calls. This behaviour was validated on Windows x64
  only; other platforms treat `open_secure()` as a hint and were not built or
  tested for this release. Secure traversal costs measurable extraction time
  (see `docs/releases/VERSION_LOG_v2.md`).
- On case-insensitive filesystems, overwriting an existing target whose
  on-disk spelling differs from the archive name only by non-ASCII case is
  rejected conservatively with `ERR_EXISTS`, even for a single entry, because
  matching spellings are checked through directory listings rather than full
  Unicode case folding. Spell the archive entry as the existing file is spelled
  on disk when replacement is intended.
- Rollback backups require read access to the existing target and create/write
  access inside the destination root; either failure returns `ERR_IO` before
  the target is changed. Failed restore or backup cleanup may leave
  `backup_<n>.tmp` files and/or the journal in the known destination-local
  `nrqba_archive_backup/` directory. Backup-cleanup failure after a successful
  extraction returns `ERR_IO` while the extracted files remain; because the
  journal is removed first, such a failure leaves orphan backups without a
  recovery journal. Later extractions skip occupied backup names, and the
  reserved directory's removal keeps reporting `ERR_IO` until leftover files
  are removed manually. Overwriting a pre-existing file requires `fs.list_dir`
  permission on the destination and existing parent directories; listing
  failure returns `ERR_IO`. Non-existing non-ASCII duplicate targets are caught
  only at the exclusive-create recheck/rollback. The `Result<bool, int>` API
  reports a rollback, restore or backup-cleanup failure only as `ERR_IO` (it
  cannot identify the failed path or return the leftover backup path).
- Hard-link refusal at preflight checks the target's link count before output
  is written. A link created by another actor after preflight and before the
  truncation can still cause truncation through the alias; quiesce the
  destination against concurrent actors when using `overwrite=true`.
- Interrupted-extraction recovery is cooperative and explicit. The journal is
  written before targets change and flushed, but there is no atomic rename or
  directory fsync, so power loss can lose or truncate the journal or backup
  bytes. Call `recover_extraction(destination)` after process termination or a
  failed rollback and quiesce other destination writers first; extraction never
  runs recovery implicitly. A journal and backups changed together by an actor
  with destination write access pass CRC consistency checks because they are
  not authenticated; the destination trust boundary still applies. Recovery
  retries are safe around backup deletion (targets already matching the recorded
  pre-image are accepted), but a failure to remove the backup root or created
  destination root after the journal commit reports `complete=false` without a
  retry journal, and unknown stale files in the reserved directory prevent
  removing that directory.
- Extract untrusted archives into a fresh destination with `overwrite=false`.
- Filesystem metadata restoration is limited to archive metadata reporting.
  Extracted files do not receive archived permissions, ownership or timestamps.
- Long entry paths are subject to the host operating system's path length
  limits during extraction (for example, Windows path limits on deep fixtures).
- `write_new_file` is a cooperative existence-check helper, not an atomic lock.
- ZIP timestamps use DOS 2-second resolution and are converted to UTC Unix
  seconds.

## Examples

Create a ZIP archive:

```nrqoba
import archive;
import list;
import result;

int function main() {
    var archive.ArchiveWriter writer = archive.ArchiveWriter.create_zip();
    var list.List<uint8> data = list.list_new<uint8>(4);
    list.list_push<uint8>(&data, 65 as uint8);
    list.list_push<uint8>(&data, 66 as uint8);
    let added = writer.add_file("docs/letters.txt", &data);
    let written = writer.write_to_file("letters.zip");
    if (added.is_ok() && written.is_ok()) {
        print("written");
    }
    return 0;
}
```

List and extract defensively:

```nrqoba
import archive;
import result;

int function main() {
    let result.Result<archive.ArchiveReader, int> opened = archive.open_archive("letters.zip");
    switch (opened) {
        case Result.Ok(archive.ArchiveReader reader): {
            let archive.ArchiveInfo info = reader.info();
            let result.Result<bool, int> extracted =
                reader.extract_to("out", archive.default_extract_options());
        }
        case Result.Err(int code): { print(code); }
    }
    return 0;
}
```

## Tests

- `std_archive_roundtrip`: ZIP/TAR round trips, metadata, overwrite policy,
  writer path validation, empty archives and large payloads.
- `std_archive_external`: Python-generated ZIP/TAR fixtures, including data
  descriptors, stored/deflated entries, directories, Unicode names and long
  names.
- `std_archive_interop`: Python `zipfile`/`tarfile` independently validate
  archives created by Nirqoba.
- `std_archive_negative`: traversal, absolute, drive, UNC, backslash, reserved
  names, symlinks/hard links, duplicates, prefix conflicts, bad CRC, encrypted
  and unsupported methods, truncated/corrupt data, bombs and limits.
- `std_archive_reparse`: refuses directory junctions as destination, as existing
  destination prefixes, and inside destination paths.
- `std_archive_adversarial` (`1.097-psi`): exact compression-ratio boundary
  (floor/remainder), Unicode case-collision rollback, partial/corrupt entry
  rollback, and cleanup of all created paths.
- `std_archive_preflight` (`1.098-psi`): extraction preflight failures leave no
  output, empty and Unicode entries round-trip, overwrite and collision policy,
  and reparse-point/unsafe-target rejection through the secure extraction path.
- `std_archive_overwrite_rollback`: on case-insensitive filesystems, non-ASCII
  case aliases of pre-existing targets are rejected under `overwrite=true`
  without modifying the original, distinct Unicode paths still overwrite
  correctly, a multi-entry failure after an overwrite restores the original
  large file and removes new output, the destination-local backup directory is
  removed on success and rollback, and archive entries using the reserved
  `nrqba_archive_backup` name are rejected with `ERR_UNSAFE_PATH`.
- `std_fs_secure_open` (`1.098-psi`): exclusive/create/truncate secure opens,
  reparse-point ancestor and target rejection, secure directory creation and
  removal, and cleanup.
- `std_archive_cleanup` memory-model test: repeated writer, reader and metadata
  cycles return live owned text to zero.
- `tests/tools/generate_archive_fixtures.py` regenerates the deterministic
  Python fixtures.

## Benchmarks

`benchmarks/archive_compression/` measures ZIP/TAR creation, parsing and
extraction on a 64 KiB payload together with DEFLATE, CRC-32 and GZIP
operations. See its README and `results.json` for the recorded baseline.
