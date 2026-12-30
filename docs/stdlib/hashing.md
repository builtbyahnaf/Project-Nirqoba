# Cryptographic Hashing Guide

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

This guide documents the hashing foundation added in Nirqoba V2 Micro-Phase 3
(`1.008-beta`): SHA-256, SHA-512, incremental contexts, streaming file hashing,
digest utilities and their ownership, limit and security contracts.

The public module is `lib/std/hash.nrqba` (`import hash;`). It is written in
portable Nirqoba, uses only the existing standard library, and adds no external
dependency, compiler change or runtime change. It does not implement Altair.

---

## 1. Algorithms and Standards

| Algorithm | Standard | Digest size | Hex characters | Status |
|---|---|---:|---:|---|
| SHA-256 | FIPS 180-4 | 32 bytes | 64 | Primary |
| SHA-512 | FIPS 180-4 | 64 bytes | 128 | Secondary |

Both implementations are pure Nirqoba and portable:

- SHA-256 works on native `uint32` wrapping arithmetic for its state words,
  message schedule and round functions. Finished digests still expose each
  32-bit word in the low bits of one `HashDigest.words` element (`uint64[8]`).
- SHA-512 works on native `uint64` wrapping arithmetic and tracks the input
  length as two 64-bit words (`total_lo`, `total_hi`), producing the full 128-bit
  bit-length field required by FIPS 180-4.
- Byte input has no text interpretation: every `uint8` from `0` through `255`
  is hashed exactly. String input hashes the raw UTF-8 bytes of the string. No
  Unicode normalization, case folding or newline conversion is performed.
- Block assembly is explicit big-endian. Results do not depend on host
  endianness, word alignment or pointer width.

MD5, SHA-1, SHA-3, BLAKE2/BLAKE3, HMAC, signatures, encryption and
password-hashing functions are not implemented and are not recommended here.
This module is a digest foundation, not a general security protocol library.

---

## 2. Quick Start

### 2.1 One-shot hashing

```nirqoba
import hash;

int function main() {
    let hash.HashDigest digest = hash.sha256_string("abc");
    let string_owned hex = hash.digest_hex(&digest);
    print(hex);
    return 0;
}
```

Output:

```text
ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad
```

`sha512_string` has the same shape and produces the 128-character SHA-512
digest.

### 2.2 Incremental hashing

```nirqoba
import hash;
import list;

int function main() {
    var hash.Sha256Context ctx = hash.Sha256Context.create();
    ctx.update_string("ab");
    var list.List<uint8> bytes = list.list_new<uint8>(1);
    list.list_push<uint8>(&bytes, 99 as uint8); // 'c'
    ctx.update(&bytes);
    ctx.update_byte(120 as uint8); // 'x'
    let hash.HashDigest digest = ctx.finalize();
    let string_owned hex = hash.digest_hex(&digest);
    print(hex);
    return 0;
}
```

### 2.3 Streaming file hashing

```nirqoba
import hash;
import result;

int function main() {
    let result.Result<hash.HashDigest, int> hashed =
        hash.sha256_file("assets/data.bin");
    switch (hashed) {
        case Result.Ok(hash.HashDigest digest): {
            let string_owned hex = hash.digest_hex(&digest);
            print(hex);
        }
        case Result.Err(int code): {
            print(code);
        }
    }
    return 0;
}
```

`sha256_file` uses a 64 KiB read buffer. `sha256_file_with_buffer(path, size)`
selects a different chunk size; `sha512_file` and `sha512_file_with_buffer`
provide the same functions for SHA-512.

### 2.4 Checking a digest

```nirqoba
import hash;

bool function check_abc() {
    let hash.HashDigest digest = hash.sha256_string("abc");
    return hash.digest_matches_hex(
        &digest,
        "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD"
    );
}
```

`digest_matches_hex` accepts upper-case or lower-case expected hexadecimal text.
`digest_compare` compares two finished digests. Neither is a constant-time
comparison.

---

## 3. Public API Inventory

All public declarations live in `module hash` in `lib/std/hash.nrqba`.

### 3.1 `HashDigest`

```nirqoba
public struct HashDigest {
    public uint64[8] words;
    public int byte_length;
}
```

- `words` stores the eight digest state words in big-endian byte order. SHA-256
  stores each 32-bit word in the low bits of one element; SHA-512 uses all 64
  bits of each element.
- `byte_length` is `32` for SHA-256 and `64` for SHA-512.
- `HashDigest` has only value fields. It owns no heap buffer, so copies are
  independent and no scope cleanup is needed for the digest value itself.
- The fields are public for interoperability. Treat them as read-only. Values
  produced by the hash functions always use the field layout above; do not
  construct arbitrary values and pass them to the utilities.

### 3.2 Digest and hexadecimal utilities

| Signature | Returns | Notes |
|---|---|---|
| `digest_hex(borrow ptr HashDigest digest) -> string_owned` | Owned lower-case hex text | 64 characters for SHA-256, 128 for SHA-512. Caller scope releases the string. |
| `digest_length(borrow ptr HashDigest digest) -> int` | Digest length in bytes | `32` or `64`. |
| `digest_hex_length(borrow ptr HashDigest digest) -> int` | Hex length in characters | `64` or `128`. |
| `digest_bytes(borrow ptr HashDigest digest) -> list.List<uint8>` | Owned raw byte list | Caller scope releases the list. |
| `digest_compare(borrow ptr HashDigest left, borrow ptr HashDigest right) -> bool` | Equality | Ordinary early-exit comparison; not constant-time. |
| `digest_matches_hex(borrow ptr HashDigest digest, string expected_hex) -> bool` | Match result | Upper/lower case accepted in `expected_hex`; length and digits must match. |
| `hex_encode(borrow ptr list.List<uint8> bytes) -> string_owned` | Owned lower-case hex text | Encodes arbitrary bytes without separators. |
| `hex_decode(string hex) -> result.Result<list.List<uint8>, int>` | Owned byte list or error | Accepts upper/lower case. `Err(1)` for odd length, `Err(2)` for a non-hexadecimal character. |

Empty input to `hex_encode` produces an empty owned string. Empty input to
`hex_decode` produces an empty byte list. `digest_bytes` and `digest_hex`
produce independent owned results and do not modify the digest.

### 3.3 SHA-256

```nirqoba
public class Sha256Context {
    public static function create() -> Sha256Context;
    public void function reset();
    public void function update(borrow ptr list.List<uint8> data);
    public void function update_string(string text);
    public void function update_byte(uint8 value);
    public HashDigest function finalize();
}

public HashDigest function sha256(borrow ptr list.List<uint8> data);
public HashDigest function sha256_string(string text);
public result.Result<HashDigest, int> function sha256_file(string path);
public result.Result<HashDigest, int> function sha256_file_with_buffer(
    string path,
    int buffer_size
);
```

- `update` borrows the byte list; the caller retains ownership.
- `update_string` hashes the raw UTF-8 bytes of `text`.
- `update_byte` hashes one byte.
- Empty updates are valid and change no state.
- `finalize` pads and finishes the current digest, returns a `HashDigest`, and
  resets the context to the empty-input state.
- `sha256_file` uses a 64 KiB buffer. `sha256_file_with_buffer` clamps any
  `buffer_size < 1` to `1`.

### 3.4 SHA-512

```nirqoba
public class Sha512Context {
    public static function create() -> Sha512Context;
    public void function reset();
    public void function update(borrow ptr list.List<uint8> data);
    public void function update_string(string text);
    public void function update_byte(uint8 value);
    public HashDigest function finalize();
}

public HashDigest function sha512(borrow ptr list.List<uint8> data);
public HashDigest function sha512_string(string text);
public result.Result<HashDigest, int> function sha512_file(string path);
public result.Result<HashDigest, int> function sha512_file_with_buffer(
    string path,
    int buffer_size
);
```

`Sha512Context.finalize()` has the same lifecycle, ownership and buffer rules
as `Sha256Context`.

### 3.5 Context memory use

Each context owns two deterministic buffers created by `create()`:

| Context | Block buffer | Schedule buffer | Approximate buffer bytes |
|---|---:|---:|---:|
| `Sha256Context` | 64 bytes | 64 x 4 bytes | 320 |
| `Sha512Context` | 128 bytes | 80 x 8 bytes | 768 |

Buffers are allocated once per context and are reused across `update`, `reset`
and `finalize` calls. CDMM releases them once when the context leaves scope.
There is no hidden global state and no per-update allocation.

---

## 4. Finalization, Reset and Lifecycle

- `create()` returns an empty-input context. Its digest is the standard empty
  digest for the algorithm.
- `update*` accumulates input and compresses only full blocks. Partial bytes
  stay in the context block buffer. `update` batches consecutive full blocks
  already in the caller's byte list, compresses them directly from list storage
  without staging copies, and adds their total byte count once.
- SHA-256 and SHA-512 round constants are static `SHA256_K` / `SHA512_K`
  tables; rotations are written inline in the block compression loops. This is
  still portable scalar Nirqoba code with no SHA-NI or runtime dependency.
- `finalize()` performs FIPS 180-4 padding: append `0x80`, append zero bytes
  until the length field position, then append the big-endian bit length. If
  there is not enough room for the length field, one extra block is compressed.
  SHA-256 appends a 64-bit bit length; SHA-512 appends a 128-bit bit length.
- After the final compression, `finalize()` copies the state words into the
  returned `HashDigest` and resets the context to the initial empty-input state.
  The context buffers remain allocated and can be reused immediately.
- Calling `finalize()` twice without new input returns the empty digest on the
  second call.
- `reset()` discards all buffered input and counters without returning a
  digest. Buffers and their addresses do not change.
- A finished `HashDigest` is independent of its context. Later updates, resets
  or finalize calls do not change an earlier digest.
- Separate contexts are independent. A single context must be used by one
  thread at a time; do not call methods on the same context concurrently.
- `finalize` does not clear or overwrite caller input lists.

---

## 5. Ownership and Memory Rules

- `update*` and `digest_*` / `hex_encode` arguments use `borrow ptr` or
  `string` and remain owned by the caller.
- `HashDigest` is a value struct with no owned fields. Copying it copies its
  words and byte length; no cleanup hook is needed. This also makes digests safe
  to return from helpers, store in records and create inside loops without a
  cleanup obligation for the digest itself.
- `digest_hex`, `hex_encode`, `digest_bytes` and `hex_decode` return owned
  strings or byte lists. The caller's scope releases them through CDMM.
- Context classes own their block and schedule buffers. CDMM scope cleanup
  releases both buffers exactly once; do not call `memory.deallocate` on
  context fields and do not keep raw field pointers after the context dies.
- File hashing creates a context and an owned read chunk per loop iteration.
  Every chunk result is consumed or released by the switch handling before the
  next read. Error paths close the file and release the context and chunks.
- No global table, cache or live registry is used, so concurrent hashing on
  separate contexts has no shared ownership state.

---

## 6. Errors and Limits

### 6.1 Error values

- `hex_decode` uses `Err(1)` when the input length is odd and `Err(2)` when a
  character is not an ASCII hexadecimal digit. It returns `Ok(list)` otherwise.
- `sha256_file`, `sha512_file`, `sha256_file_with_buffer` and
  `sha512_file_with_buffer` return `Result<HashDigest, int>`. An `Err(code)`
  carries the filesystem error code from the `fs.File` open, read or close
  operation. The same rules apply to missing paths, directories passed as
  files, and read or close failures.
- A failed file hash returns no digest. Partial input is discarded when the
  context leaves scope.
- `digest_matches_hex` returns `false` for wrong length, wrong digits or an
  invalid expected character; it has no separate error value.

### 6.2 Limits

- SHA-256 processes input lengths up to the FIPS 180-4 64-bit bit-length limit;
  the module tracks the byte count in one 64-bit word and shifts it to bits
  during padding. SHA-512 tracks a 128-bit byte count and emits the full 128-bit
  bit length.
- File hashing memory use is bounded by the read buffer plus the context
  buffers and the per-chunk list. It does not load the whole file into memory.
  The default buffer is 65,536 bytes; a buffer size below 1 is raised to 1.
  Very large buffer sizes are limited by available memory and list indexing
  width.
- One-shot `sha256` / `sha512` take an in-memory byte list; the caller provides
  that list and its size is limited by available memory and the list length
  type.
- The digest utilities do not normalize input text and do not accept wildcard
  or partial hex strings. A digest has a fixed 32- or 64-byte length.
- The module does not expose a streaming digest object. To hash a stream,
  create a context and call `update` on each chunk.
- No null bytes or invalid UTF-8 are produced by hex output. File hashing reads
  raw bytes, including zero bytes; Nirqoba string input uses the string's byte
  length, not a delimiter scan.

---

## 7. Security Notes and Limitations

Read this section before using the module for security-sensitive work.

- **Not encryption or authentication.** Secure Hash Algorithms are one-way
  digests, not ciphers, MACs or digital signatures. This module does not encrypt
  data, authenticate messages, sign data or verify certificates.
- **Not password hashing.** SHA-256 and SHA-512 are fast general-purpose
  hashes. Do not hash passwords or other low-entropy secrets with them. Use a
  dedicated memory-hard password-hashing function (for example Argon2id,
  scrypt or bcrypt through a future opt-in library); none is included here.
- **No HMAC or keyed mode.** There is no HMAC, KMAC, HKDF or keyed hashing API
  in this module. Hashing a secret together with a message as
  `sha256(secret || message)` is not a secure MAC construction. Do not present
  this module as providing authenticated integrity.
- **No constant-time guarantee.** `digest_compare` and `digest_matches_hex`
  return early on the first mismatch. Their timing can reveal how many prefix
  characters match. No constant-time comparison has been implemented or
  validated. Do not use them to compare secret-derived values where timing
  matters. In particular, they are not suitable for MAC or token verification.
- **Digest values are not secret by default.** A `HashDigest` stores words in
  ordinary memory and `digest_hex` / `digest_bytes` create ordinary owned
  buffers. Zeroization, locked memory and memory-hardening APIs are not part of
  this phase.
- **Input validation is the caller's job.** The hash functions deliberately
  hash arbitrary bytes. They do not validate UTF-8, check file contents or
  reject NUL bytes. Length extension properties of SHA-256 and SHA-512 apply
  when they are used naively as MACs; that is a reason to use a proper MAC,
  not a property this module fixes.
- **Collision and preimage assumptions.** Security relies on the standard
  cryptographic assumptions for SHA-256 and SHA-512 as specified by FIPS 180-4.
  Truncated digests and custom post-processing are outside this module's scope.
- **No side-channel hardening claim.** The implementations avoid data-dependent
  branches based on message bytes, but no formal constant-time analysis, power
  analysis or fault-injection resistance is claimed. Treat secret keys as out of
  scope for this phase.
- **Error paths do not expose secrets.** File errors return filesystem error
  codes, not file contents. No logging is performed by this module.

---

## 8. Cross-Platform and Platform Contract

- The hashing code is pure Nirqoba and contains no Windows-specific calls,
  pointers to OS structures or endianness assumptions. It is intended to port
  to other 64-bit targets without algorithm changes.
- File hashing uses `fs.File.open_existing` and `read_chunk` from
  `lib/std/fs.nrqba`; path syntax, file sharing and error codes therefore follow
  that layer's platform behavior. Paths are UTF-8 at the API boundary.
- Files are read as binary chunks. No newline translation, character encoding
  conversion or BOM handling is applied.
- `int` is the language's 64-bit machine word on the current Windows x64 target.
  Buffer sizes, list lengths and digest lengths are checked against the
  platform's available address space.
- Current verification is on `x86_64-pc-windows-msvc` (Windows x64). Linux and
  macOS backends are outside this phase and were not tested.
- Determinism contract: for the same byte sequence and algorithm, the digest
  and its hexadecimal form are identical across platforms, compilers and
  optimization levels. Correctness does not depend on host endianness.

---

## 9. Hardware Acceleration Investigation

The current phase ships a portable baseline only. No SHA instruction-set
acceleration is enabled or claimed.

Findings from the existing compiler/runtime surface:

- The runtime exposes a general CPU feature query
  (`nrq_system_cpu_features` in the Windows system layer) with feature bits for
  SSE2, AVX and AVX2. It does not expose a SHA-NI detection bit and there is no
  hashing runtime dependency or crypto library linked into `nirqoba_runtime`.
- The compiler has target profile controls (`--target-profile`, `--target`,
  `--target-cpu`, `--target-features`) and LLVM optimization passes, but no
  per-function runtime dispatch mechanism for selecting an accelerated hashing
  backend from a portable build.
- Windows/x64 processors that implement SHA extensions can execute the
  SHA-256 round instructions (`SHA256RNDS2`, `SHA256MSG1`, `SHA256MSG2`, and
  related instructions). A future accelerated backend would need:
  1. CPU feature detection for SHA-NI (for example CPUID leaf 7 EBX bit 29,
     plus OS xstate enablement where relevant) exposed through the runtime or a
     platform crate.
  2. A portable scalar fallback that remains the correctness reference.
  3. A build or runtime dispatch path that selects the accelerated path only on
     supported CPUs, without breaking the portable target profile.
  4. Independent verification against the existing FIPS 180-4 known-answer
     vectors and incremental boundary tests on accelerated hardware.
- No compiler or runtime C++ change was made in this phase. Adding an
  accelerated path would be a later, separately verified change; until then all
  measurements and behavior belong to the portable baseline.

This investigation is recorded as future work, not as an implemented feature.

---

## 10. Benchmark Baseline

The reproducible harness is in `benchmarks/hashing/`. Run:

```powershell
python benchmarks/hashing/run_benchmark.py
```

The runner compiles the benchmark with `-O2`, checks loop checksums and
validates digest output against Python `hashlib`, then writes `results.json`.

Baseline environment recorded in `results.json`:

- Compiler: `build/msvc-dev/bin/nirqoba.exe` (`Nirqoba version 1.008-beta`;
  configuration `RelWithDebInfo`, compile flag `-O2`)
- Platform: `win32`, AMD64
- CPU: `Intel64 Family 6 Model 154 Stepping 4, GenuineIntel`, 12 logical CPUs
- Workload input pattern: `byte[i] = (i * 37 + 11) % 256`

Measured `1.008-beta` baseline (pre-change; not re-measured after the SHA-256
native `uint32` rewrite; see `benchmarks/hashing/README.md` for the full table
and `results.json` for raw metrics):

| Workload | Algorithm | Throughput (MiB/s) | Latency (us/hash) |
|---|---|---:|---:|
| Small one-shot, 64 B x 1000 | SHA-256 | 85.25 | 0.716 |
| Small one-shot, 64 B x 1000 | SHA-512 | 163.63 | 0.373 |
| Medium one-shot, 64 KiB x 16 | SHA-256 | 202.59 | 308.500 |
| Medium one-shot, 64 KiB x 16 | SHA-512 | 381.83 | 163.688 |
| Large one-shot, 1 MiB x 4 | SHA-256 | 209.44 | 4,774.75 |
| Large one-shot, 1 MiB x 4 | SHA-512 | 439.66 | 2,274.50 |
| Incremental, 4 KiB x 256 x 2 | SHA-256 | 217.56 | - |
| Incremental, 4 KiB x 256 x 2 | SHA-512 | 498.88 | - |
| File, 4 KiB buffer x 4, 1 MiB | SHA-256 | 111.82 | 8,943.25 |
| File, 16 KiB buffer x 4, 1 MiB | SHA-256 | 171.54 | 5,829.50 |
| File, 64 KiB buffer x 4, 1 MiB | SHA-256 | 161.08 | 6,208.25 |
| File, 4 KiB buffer x 4, 1 MiB | SHA-512 | 281.75 | 3,549.25 |
| File, 64 KiB buffer x 4, 1 MiB | SHA-512 | 236.98 | 4,219.75 |

Separated filesystem/streaming overhead (derived by subtracting the in-memory
1 MiB one-shot latency from each file run; includes open, read, chunk-list copy
and close):

| File workload | Overhead (us/hash) |
|---|---:|
| SHA-256, 4 KiB buffer | 4,168.50 |
| SHA-256, 16 KiB buffer | 1,054.75 |
| SHA-256, 64 KiB buffer | 1,433.50 |
| SHA-512, 4 KiB buffer | 1,274.75 |
| SHA-512, 64 KiB buffer | 1,945.25 |

Notes:

- Throughput uses MiB/s (1 MiB = 1,048,576 bytes). Latency is total time
  divided by iterations.
- Timings are machine-dependent and vary with background load. Compare changes
  on the same machine using raw `results.json` values.
- In the `1.008-beta` baseline above, the portable SHA-512 path measured higher
  throughput than the portable SHA-256 path. SHA-256 has since been rewritten
  to native `uint32` state, message-schedule and round arithmetic, and both
  algorithms now use static round-constant tables, inline rotations and
  direct compression of full list blocks. The table above predates those
  changes and is retained as the historical `1.008-beta` record.
- `1.102-beta` paired measurements (three recorded sessions, one warmup, shared
  Windows x64 host) are recorded in
  `benchmarks/stdlib_perf/results-1.102-beta-windows-x64.json`. Candidate
  medians in that run improved `digest_hex` by 89.5% (3/3 sessions),
  one-shot SHA-256 block hashing by 6.8% (3/3), and one-shot SHA-512 block
  hashing by 10.9% (3/3). Incremental 4 KiB chunk hashing was mixed
  (`+2.1%` SHA-256, `-4.0%` SHA-512 on a noisy host), so no incremental
  speedup is claimed from those sessions. `digest_hex` and `hex_encode` format
  each byte through a static two-digit table, and `digest_hex` walks the eight
  state words directly for 32- and 64-byte digests.
- No SHA-NI or other hardware acceleration is used in these numbers.

### `1.151-beta` paired check

The `1.151-beta` runtime-hardening pass re-ran the standard-library paired
harness against `1.147-beta` (`81e6c3b2`), six alternating sessions after one
warmup, with matched checksums. Raw sessions and dispersion are in
`benchmarks/stdlib_perf/results-1.151-beta-windows-x64.json`.

- `hash_digest_hex_us` (same digest-to-hex path, candidate compiler/runtime):
  baseline median `2094.0` us, candidate `1746.0` us, **16.6% improvement,
  6/6 wins**. This reproduces the earlier `digest_hex` gain.
- One-shot SHA-256 `20248.0` -> `20914.0` us (`-3.3%`, `2/6`), SHA-512
  `12787.0` -> `13341.0` us (`-4.3%`, `0/6`); incremental SHA-256
  `13532.0` -> `13801.5` us (`-2.0%`, `3/6`), SHA-512 `8470.0` -> `8424.5` us
  (`+0.5%`, `3/6`). These are mixed/shared-host observations and are **not**
  claimed as SHA speedups; the SHA implementation itself was not changed in
  this milestone.

Accepted SHA limits remain: partial-block and `update_string`/`update_byte`
paths still copy byte-by-byte; incremental timings remain mixed; there is no
SHA-NI or other hardware-accelerated path in this release. The audit did not
find a verifiable basis for a hardware path in the current runtime/compiler
surface, so none was added or claimed.

---

## 11. Tests and Verification

The hashing phase adds these integration fixtures under
`tests/integration/positive/`:

| Fixture | Coverage |
|---|---|
| `std_hash_sha256_conformance` | FIPS 180-4 SHA-256 known-answer vectors: empty, `abc`, quick brown fox, two-block and multi-block NIST strings, UTF-8 text, bytes `0..255`, repeated `abc`, 64 zero bytes, block-boundary lengths 55/56/63/64/65/127/128/129 and one million `a` bytes. |
| `std_hash_sha512_conformance` | SHA-512 known-answer vectors for the same categories, including 128-byte block boundaries 55/56/111/112/127/128/129 and one million `a` bytes. |
| `std_hash_digest_utils` | `digest_hex`, lengths, `digest_bytes`, `digest_compare`, `digest_matches_hex` case handling, `hex_encode`, `hex_decode` errors and round trips. |
| `std_hash_digest_batching` | Multi-block one-shot, full-list update and uneven chunked updates for SHA-256/SHA-512 against published 4 KiB pattern digests; exact 64/128-character `digest_hex`; full-range `hex_encode` and `hex_decode` round trips. |
| `std_hash_incremental` | Uneven chunk splits, empty updates, byte-by-byte input, split UTF-8 string updates and mixed list/string/byte updates. |
| `std_hash_lifecycle` | Initial empty state, finalize auto-reset, repeated reuse, explicit reset, independent contexts and a 200-round create/finalize cleanup loop. |
| `std_hash_file` | Empty, small, binary with NUL, 100,000-byte large file vs in-memory hash, buffer sizes 1/2/7/64/4096/0/-5, odd buffers 17/37, Unicode filename/content, identical content under different names, missing-file and directory errors, cleanup. |
| `std_hash_boundaries` | Lengths 0..140 across all relevant block splits for SHA-256 and SHA-512, one-shot vs incremental, plus byte updates across boundaries. |
| `std_hash_binary` | NUL/high-byte patterns, zeros, `0xFF` repeats, alternating `00`/`FF`, and incremental equivalents. |
| `std_hash_altair_integrity` | Dependency verification and tamper detection, SHA-512 package checksum, source verification, artifact content ID, cache/new artifact comparison and missing-dependency errors. |

A memory-model case `tests/memory_model/hash_context_cleanup/` checks that
returned digests hold no heap text and that repeated context
create/finalize/destroy cycles release their buffers without double-free or
leaked strings.

The full suite is run with:

```text
python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --configuration RelWithDebInfo
./build/msvc-dev/tests/nirqoba_unit_tests.exe
```

See `docs/releases/VERSION_LOG_v2.md` for the recorded `1.008-beta` result counts.
