# Cryptography (`crypto`, `random`, key lifecycle)

This document describes the S4 cryptography API exposed by `lib/std/crypto.nrqba`
and the secure-random wrappers in `lib/std/random.nrqba`. The implementation
uses the operating system's reviewed cryptographic provider; Nirqoba does not
implement cryptographic primitives, custom protocol frames or alternative TLS
stacks.

## 1. Provider architecture

The runtime selects one provider at compile time through a C ABI declared in
`runtime/include/nirqoba/runtime/crypto.h`:

| Platform | Provider | Backend |
|---|---|---|
| Windows | `windows-cng` | CNG/BCrypt primitives plus Crypt32 certificate and RSA public-key handling |
| Linux | `openssl` | OpenSSL `libcrypto` mirror (source-qualified only; not platform-qualified in this milestone) |

There is no runtime fallback provider. If an algorithm or property is not
available, the call fails explicitly with an `Unsupported` or
`ProviderFailure` error. Provider information and capability bits are
available from `crypto.provider_id()`, `crypto.provider_name()`,
`crypto.provider_capabilities()`, `crypto.has_random()`,
`crypto.has_sha256()`, `crypto.has_sha512()`,
`crypto.has_hmac_sha256()`, `crypto.has_hmac_sha512()`,
`crypto.has_hkdf_sha256()`, `crypto.has_aead_aes256_gcm()`,
`crypto.has_constant_time_equal()`, `crypto.has_key_lifecycle()`,
`crypto.has_certificate_verification()` and
`crypto.has_rsa_pss_sha256_verification()`.

All provider errors map to `crypto.CryptoError`; `crypto.error_name(error)`
returns a stable lowercase name. Diagnostics never contain key bytes,
plaintext, provider handles or secret internal state. Initialization is
handled by the provider on demand; concurrency and cleanup are owned by the
runtime and provider key registry.

### Error names

| `CryptoError` | Name | Meaning |
|---|---|---|
| `InvalidArgument` | `invalid_argument` | Invalid pointer, length, parameter, algorithm or malformed input |
| `Unsupported` | `unsupported` | Algorithm or operation not provided on this target |
| `ProviderFailure` | `provider_failure` | Provider failure or unexpected internal status |
| `EntropyFailure` | `entropy_failure` | OS/provider entropy source failed |
| `AuthenticationFailed` | `authentication_failed` | AEAD authentication tag verification failed |
| `BufferTooSmall` | `buffer_too_small` | Caller output buffer is too small |
| `KeyStateError` | `key_state_error` | Key is not in a usable lifecycle state |
| `KeyExpired` | `key_expired` | Key lease expired |
| `KeyRevoked` | `key_revoked` | Key was revoked |
| `KeyDestroyed` | `key_destroyed` | Key was destroyed |
| `NotExportable` | `not_exportable` | Key was created non-exportable |
| `VerificationFailed` | `verification_failed` | Certificate chain/hostname or signature verification failed |
| `ConfigurationError` | `configuration_error` | Allocation or configuration failure |

## 2. Cryptographic randomness

`crypto.random_bytes(length)` returns `length` bytes from the OS/provider
CSPRNG. Valid lengths are `0..1048576`; zero is valid and the maximum is one
MiB per call. `crypto.random_nonce(length)` accepts `8..64` bytes and
`crypto.new_aead_nonce()` returns a fresh 12-byte AES-GCM nonce.
`crypto.random_u64()` returns a CSPRNG-backed unsigned 64-bit value.

Failure of the entropy provider returns `EntropyFailure`. There is no fallback
to clocks, counters, cycle estimates, Xoshiro256** or any other ordinary PRNG.
Nonces must be unique for each encryption under a given key; the runtime
validates nonce length but cannot detect caller-side reuse of a nonce.

The `random` module separates ordinary deterministic and non-cryptographic
generators from secure randomness:

- `random.Rng` and its methods (`next_u64`, `next_int`, `next_float`, ...) are
  the existing fast, deterministic Xoshiro256** stream. They are not
  cryptographically secure and their behavior is unchanged.
- `random.secure_bytes(length)`, `random.secure_nonce(length)` and
  `random.secure_u64()` forward directly to the CSPRNG functions above and fail
  with the same `CryptoError` values. They never fall back to `Rng`.
- `Rng.from_entropy()` remains a convenience seed mixer based on clocks and
  cycles for ordinary simulations. Do not use it for keys, nonces, tokens or
  other security-sensitive values.

## 3. Primitives

Existing SHA-256 and SHA-512, incremental hashing and streaming file hashing
remain in the `hash` module and use the same provider.

- **HMAC:** `crypto.hmac_sha256(key, data)` returns 32 bytes and
  `crypto.hmac_sha512(key, data)` returns 64 bytes. Keys and messages may be
  empty; pointer arguments must be non-null lists. One-shot keys have no
  application-defined maximum length; provider-backed HMAC keys have the bounds
  described in section 4.
- **HKDF:** `crypto.hkdf_sha256(salt, ikm, info, output_length)` implements
  RFC 5869 extract-and-expand. `salt` and `info` are non-null lists (empty
  lists are valid); `output_length` must be `1..8160`. Empty salt is treated as
  32 zero bytes.
- **AEAD:** `crypto.aead_aes256_gcm_seal(key, nonce, aad, plaintext)` returns a
  `Sealed` value containing `ciphertext` and a 16-byte `tag`.
  `crypto.aead_aes256_gcm_open(key, nonce, aad, ciphertext, tag)` returns the
  plaintext list. Decryption requires a 32-byte key, a 12-byte nonce and a
  16-byte tag. Authentication failure returns `AuthenticationFailed`; open
  does not return unauthenticated plaintext. AAD may be empty.
- **Constant-time comparison:** `crypto.constant_time_equal(left, right)`
  compares equal-length byte lists through the provider and returns `false` for
  different lengths. It is a building block only: callers must not branch on
  secret-derived results in contexts that require constant-time execution.
- **Signatures and certificates:** see section 6.

No bespoke ciphers, hashes, KDFs or padding schemes are implemented. Password
hashing is not provided by this module and is not substituted for HKDF or
ordinary hashing.

## 4. Key lifecycle and provider-backed handles

`crypto.Key` wraps an opaque provider/runtime key handle. Handles are never
caller-chosen and cannot be reconstructed from raw bytes. Keys can be:

- **Generated:** `crypto.Key.generate(algorithm, exportable, ttl_ms)` with
  `crypto.key_algorithm_aes256_gcm()` (32-byte key),
  `crypto.key_algorithm_hmac_sha256()` (32-byte generated key) or
  `crypto.key_algorithm_hmac_sha512()` (64-byte generated key).
- **Imported:** `crypto.Key.from_bytes(algorithm, raw_bytes, exportable, ttl_ms)`.
  AES-256-GCM requires exactly 32 bytes; HMAC-SHA256 accepts 1..64 bytes;
  HMAC-SHA512 accepts 1..128 bytes. Invalid lengths, null lists, unknown
  algorithms and unknown flags are rejected.
- **Used:** `key.hmac_sha256(data)`, `key.hmac_sha512(data)`,
  `key.aead_seal(nonce, aad, plaintext)` and
  `key.aead_open(nonce, aad, ciphertext, tag)`. The operation algorithm must
  match the key type; mismatches return `InvalidArgument`.
- **Derived:** `key.derive_hkdf(salt, info, output_length, algorithm, exportable, ttl_ms)`
  derives an independent child key with HKDF-SHA256 over the parent's raw key
  bytes as IKM. The parent must be active. The child's lease never extends
  beyond the parent's remaining lease when the parent has an expiry. An
  explicit longer child TTL is rejected with `InvalidArgument`.
- **Rotated:** `key.rotate(exportable, ttl_ms)` generates a fresh key of the
  same algorithm, revokes the old key and returns the replacement. If
  generation fails, the old key stays active.
- **Revoked:** `key.revoke()` invalidates future operations while an operation
  that already started completes. A revoked key cannot be used, exported or
  rotated.
- **Destroyed:** `key.destroy()` marks the handle destroyed, waits for
  in-flight operations to finish, best-effort zeroes runtime copies and frees
  storage. `Key` also implements `Drop`, which destroys an owned key at scope
  exit. Destroy is idempotent for a destroyed handle; operations after
  destruction return `KeyDestroyed`.
- **Inspected:** `key.status()` returns `active`, `expired`, `revoked` or
  `destroyed` status values; `key.fingerprint_sha256()` returns the SHA-256
  digest of the raw key bytes only for exportable keys. Fingerprints must not
  be treated as secret-free if the key has low entropy.

`ttl_ms < 0` means no expiry; `0` expires immediately; positive values are a
monotonic millisecond lease. Expired keys return `KeyExpired` for use, export
and derivation and report `expired` status.

Exportable keys can be read with `key.export_bytes()`. Non-exportable keys
stay inside the provider boundary: `export_bytes()` and fingerprinting return
`NotExportable`. Key material is returned only through explicit export and is
never printed by formatting, diagnostics, errors or status calls.

Key handles are concurrency-safe. Revocation and destroy are linearized with
operation start: an in-flight operation either completes with a valid result or
is not admitted. Destroy waits for in-flight operations before freeing storage.
Ownership of the `Key` binding is checked by the ordinary resource rules; do
not copy handles into unowned aliases.

### Integration with S3 secure memory and NVE secret flow

- Exported key bytes can be copied into an S3 secure allocation with
  `secret.acquire<uint8>(n)` followed by
  `secret.copy_bytes(storage, capacity, &raw_bytes)`. The copy is rejected
  with `false` when the source is larger than the destination; zero and release
  the secure buffer when done. The ordinary source list is not automatically
  wiped; clear it separately if needed.
- NVE secret-flow analysis treats CSPRNG output, `Key.generate`,
  `Key.from_bytes`, `Key.derive_hkdf` and `Key.rotate` as secret sources, and
  preserves secret origin through key-bound operations, export, fingerprints,
  HMAC, HKDF and AEAD transforms. Disclosure to a sink produces `NRQ4110` in
  advisory mode and `NRQ3060` under `--nve-policy=enforce`. Use
  `secret.declassify` only at a deliberate reviewed boundary.

## 5. Nonces, tags and secure-channel scope

AES-256-GCM requires a unique 12-byte nonce for each encryption under a key.
Use `crypto.new_aead_nonce()` or `crypto.random_nonce(12)` for each message.
Reusing a nonce with the same key and different plaintext destroys
confidentiality and authenticity; the API cannot detect this for the caller.
Keep the 16-byte tag with the ciphertext and authenticate all associated data
that affects interpretation.

Nirqoba does not add an application-level secure-channel protocol in S4. TLS
(section 7) is the supported authenticated transport for network communication.
The key-bound AEAD API is available for explicit storage or message
protection where the application defines framing, nonce allocation, replay
handling and key rotation. It does not by itself define a complete channel
protocol.

## 6. Certificate and signature verification

- `crypto.verify_certificate(chain_pem, roots_pem, hostname)` validates a PEM
  certificate chain whose first certificate is the leaf against explicit trust
  roots (`PEM`) for a DNS hostname or IP literal. System roots are not
  implicitly added when explicit roots are supplied. Validity time, chain
  policy and server usage are validated by the provider. Wrong hostname,
  expired, untrusted or wrong-root chains return `VerificationFailed`;
  malformed or missing input returns `InvalidArgument`.
- `crypto.verify_rsa_pss_sha256(spki_der, data, signature)` verifies an
  RSASSA-PSS signature with SHA-256 and salt length 32 bytes over `data`.
  `spki_der` is a DER SubjectPublicKeyInfo containing an RSA public key of at
  least 2048 bits. Supported mismatch or malformed inputs return
  `VerificationFailed` or `InvalidArgument`; an unsupported public-key
  algorithm returns `Unsupported`.

A valid signature proves integrity of the signed bytes and possession of the
private key. It does not prove that the signed content or software is safe.

## 7. Secure communication (TLS)

TLS is provided by the existing `tls` and `http` standard-library modules, not
by a second TLS implementation. The client enforces TLS 1.2 through TLS 1.3,
strong-crypto policy, mandatory certificate-chain and hostname verification,
and supports optional runtime capability mediation for the destination
`host:port`. See `docs/stdlib/tls.md` for the API and policy details.

## 8. Performance and qualification

A reproducible benchmark and results are in `benchmarks/crypto/`:
`run_benchmark.py` measures SHA-256, HMAC-SHA256, HKDF-SHA256, AES-256-GCM,
CSPRNG, key-bound operations, key generation/destroy, RSA-PSS verification and
local verified TLS handshakes/small requests under `-O2` on the Windows x64
RelWithDebInfo runtime. `run_ir_check.py` checks that key destruction and
secure allocation/zero/release calls remain in emitted LLVM IR and machine
object relocations after `-O2` and `-O2 --ipo=aggressive`.

Measured values are single-host records for the milestone, not portable
performance guarantees; see `benchmarks/crypto/results-1.247-beta.json` and
`benchmarks/crypto/results-ir-1.247-beta.json`.

### Platform qualification and limits

- **Windows x86_64** (`RelWithDebInfo`, Windows CNG/BCrypt provider) is the
  qualified target.
- **Linux** OpenSSL provider source is mirrored and compiled in the Linux
  build configuration, but runtime behavior and performance are **not**
  qualified in this milestone.
- Debug configuration is unsupported by design (the toolchain pins a Release
  CRT MLIR SDK).
- Key zeroization is best-effort and covers only runtime/provider-managed
  copies that can be erased. Copies in registers, stack spills, compiler
  temporaries, caller lists, external backups, provider internals or hardware
  cannot be guaranteed to be erased. Provider-backed key destruction does not
  claim hardware-backed non-exportable storage unless a provider actually
  supplies it.
- Constant-time comparison does not make surrounding Nirqoba code
  constant-time, and there is no side-channel or fault-injection guarantee.
- There is no automatic encryption of ordinary memory, no password-hashing
  API and no custom secure-channel protocol in S4.
