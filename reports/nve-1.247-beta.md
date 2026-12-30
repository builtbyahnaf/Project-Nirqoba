# NVE S4 Cryptography and Secure Communication Qualification (`1.247-beta`)

## Release identity and repository integrity

- **Baseline:** `529d2f83` (`1.242-beta`, S3 complete verified before changes).
- **Commit range:** `529d2f83..HEAD`; **54 commits** including this report
  commit (53 commits before it), starting at `8708daed` and ending at
  `21681aa1` before this report. All commits are conventional atomic commits
  with explicit staged paths and no AI attribution or co-author trailers. No
  push, tag or release was performed.
- **Version label:** `1.242-beta` -> `1.247-beta` (`CMakeLists.txt` line 11
  only); numeric project version remains `0.431.0`. The rebuilt compiler
  reports `Nirqoba version 1.247-beta`.
- **Working tree preservation:** the pre-existing dirty/untracked work was left
  untouched. Only explicit S4 paths were staged. `lib/std/hash.nrqba` was not
  modified, staged or committed. Pre-existing `docs/nve/THREAT_MODEL.md` was
  not modified, staged or committed.
- **Confidentiality:** no threat model, attack matrix, vulnerability
  inventory, exploit note, attack-path analysis, security workpaper or
  equivalent document was created, copied, staged or committed inside the
  Nirqoba project directory during S4. No threat-related workpaper was created
  for S4; therefore there is no workpaper location to report.

## Delivered APIs and provider architecture

### Provider interface

`runtime/include/nirqoba/runtime/crypto.h` defines one C ABI selected at
compile time:

- **Windows:** CNG/BCrypt (`bcrypt.lib`) plus Crypt32 for certificate-chain and
  RSA SubjectPublicKeyInfo handling; provider name `windows-cng`.
- **Linux:** OpenSSL source mirror (`libcrypto`/`libssl`); provider name
  `openssl`, **not compiled or qualified in this milestone**.

The interface provides `nrq_crypto_provider_info` with provider id, name,
version and capability bits (`RANDOM`, `SHA256`, `SHA512`, `HMAC_SHA256`,
`HMAC_SHA512`, `HKDF_SHA256`, `AES256_GCM`, `CT_EQUAL`, `KEY_LIFECYCLE`,
`CERT_VERIFY`, `RSA_PSS_SHA256_VERIFY`). Errors are explicit positive status
codes (`INVALID`, `UNSUPPORTED`, `PROVIDER`, `ENTROPY`, `AUTH`, `BUFFER`,
`KEY_STATE`, `KEY_EXPIRED`, `KEY_REVOKED`, `KEY_DESTROYED`, `NOT_EXPORTABLE`,
`VERIFY`, `CONFIG`). There is no fallback provider and no silent downgrade.
Diagnostics return only status codes/names/detail codes, never key bytes,
plaintext, provider handles or internal state. Dispatch is a compile-time
selected provider implementation behind the fixed C ABI; key registry
operations are synchronized by the runtime.

### Standard-library surface (`lib/std/crypto.nrqba`, `lib/std/random.nrqba`, `lib/std/secret.nrqba`)

- Provider/capability queries and stable `CryptoError` names.
- CSPRNG: `crypto.random_bytes` (0..1 MiB), `crypto.random_nonce` (8..64
  bytes), `crypto.new_aead_nonce` (12 bytes), `crypto.random_u64`.
- One-shot HMAC-SHA256/512, RFC 5869 HKDF-SHA256 (output 1..8160 bytes),
  AES-256-GCM seal/open (`Sealed` struct with ciphertext and 16-byte tag),
  constant-time byte-list equality.
- `crypto.Key` provider-backed opaque handles: `generate`, `from_bytes`,
  `export_bytes`, `derive_hkdf`, `rotate`, `revoke`, `destroy`, `status`,
  `fingerprint_sha256`, `hmac_sha256`, `hmac_sha512`, `aead_seal`, `aead_open`
  and `Drop`. Algorithms: `aes256_gcm`, `hmac_sha256`, `hmac_sha512`;
  status values active/expired/revoked/destroyed.
- Verification: `verify_certificate(chain_pem, roots_pem, hostname)` with
  explicit roots, and `verify_rsa_pss_sha256(spki_der, data, signature)`
  (RSASSA-PSS/SHA-256, salt length 32, RSA >= 2048 bits).
- `random.secure_bytes`, `random.secure_nonce` and `random.secure_u64`
  forward to the CSPRNG; `random.Rng` and deterministic helpers stay
  non-cryptographic with unchanged behavior.
- `secret.copy_bytes` copies an ordinary borrowed byte list into a
  caller-owned S3 secure allocation, rejecting oversize copies with `false`.

### CSPRNG guarantees

- All secure APIs call the OS/provider CSPRNG (`BCryptGenRandom` with
  `BCRYPT_USE_SYSTEM_PREFERRED_RNG` on Windows; OpenSSL RAND source mirror on
  Linux). No clock, counter, cycle, Xoshiro256** or ordinary PRNG path is used
  as a fallback.
- Argument and boundary failures return `InvalidArgument`; provider entropy
  failures map to `EntropyFailure` and propagate as errors from the std
  wrappers. Zero-length random requests are valid; requests above one MiB and
  nonce requests outside 8..64 bytes are rejected.
- **Validation limitation:** success/uniqueness/boundaries and separation from
  the ordinary PRNG are tested; an actual OS entropy-source outage was not
  fault-injected into BCryptGenRandom in this environment. The failure mapping
  and fail-closed provider call path were source-inspected, not induced by a
  test.

### Key lifecycle semantics

- Keys are generated or imported into provider/runtime storage behind opaque
  handles; handles cannot be chosen or reconstructed by callers. Import bounds
  are AES-256-GCM exactly 32 bytes, HMAC-SHA256 1..64 bytes, HMAC-SHA512
  1..128 bytes; unknown algorithms/flags and null/invalid inputs are rejected.
- `ttl_ms < 0` means no expiry, `0` expires immediately and positive values are
  a monotonic millisecond lease. Expired keys report expired and reject use,
  export and derivation.
- Child keys derived with HKDF-SHA256 from an expiring parent never outlive the
  parent lease; an explicitly longer child TTL is rejected with
  `InvalidArgument`.
- `export_bytes` and fingerprinting return `NotExportable` for non-exportable
  keys; key bytes are not exposed by formatting, errors or diagnostics.
- `rotate` generates and validates the replacement before revoking the old
  key; if generation fails the old key stays active. `revoke` rejects future
  operations while an already-started operation completes. `destroy` marks the
  handle destroyed, waits for in-flight operations, best-effort zeroes runtime
  copies and frees storage; operations afterwards return `KeyDestroyed`.
- `Key` implements `Drop` cleanup. S3 secure storage is bridged explicitly with
  `secret.copy_bytes`; the ordinary source list remains outside the secure
  allocation erasure claim.
- NVE secret-flow analysis treats CSPRNG output and key creation
  (`Key.generate`, `from_bytes`, `derive_hkdf`, `rotate`) as secret sources and
  preserves secret origin through key-bound and one-shot crypto transforms,
  HMAC/HKDF/AEAD, export and fingerprints. Disclosure produces advisory
  `NRQ4110` and enforced `NRQ3060`; no secret value is printed in diagnostics.

### TLS and secure communication

- Existing verified TLS client and HTTP integration are preserved; no second
  TLS stack or application-level secure-channel protocol was added.
- Protocol policy is TLS 1.2..TLS 1.3. Windows Schannel disables SSLv2/SSLv3/
  TLS 1.0/TLS 1.1 and uses `SCH_USE_STRONG_CRYPTO` via `TLS_PARAMETERS` in both
  handshake and post-handshake token processing. The OpenSSL mirror sets
  minimum TLS 1.2, maximum TLS 1.3, security level 2, strong cipher
  list/ciphersuites and disables renegotiation.
- Certificate-chain and hostname verification are always enabled; there is no
  option to disable verification in `ClientConfig` or `TlsStream.connect`.
  Wrong hostname, expired, untrusted and wrong-root certificates are rejected;
  legacy TLS 1.0/1.1 servers are rejected; TLS 1.2 succeeds. Custom CA
  configuration trusts only the supplied roots and does not implicitly add
  system roots. Policy metadata is exposed through
  `nrq_tls_{min_protocol_version,max_protocol_version,cipher_policy}` and
  `tls.{min_protocol_version,max_protocol_version,cipher_policy,policy_summary}`.
- Connect, handshake, read and write timeouts are honored; invalid ports,
  empty hosts and negative connect timeout fail as `InvalidConfiguration`;
  close/Drop releases native TLS/TCP resources.
- Runtime capability mediation: `nrq_cap_tls_connect` and
  `tls.TlsStream.connect_runtime(authority, host, port, config)` require an S2
  runtime grant bound to operation `tls.connect` and exact `host:port`
  resource; the operation maps to capability `net.connect` and is recognized
  by NVE under enforce policy. Authority failures return
  `TlsError.AuthorityDenied(code)`; the same verified TLS connect
  implementation runs afterwards, so verification is not weakened.
- Constant-time comparison is provided as a primitive; it does not make
  surrounding code constant-time and no side-channel/fault guarantee is
  claimed.
- CRL/OCSP revocation checking is not separately configured or guaranteed
  beyond the platform provider's chain policy. Valid signature verification
  proves integrity and key possession, not that signed content is safe.

## Validation results (Windows x64 `RelWithDebInfo`)

- **Build:** `scripts/build.ps1 -Configuration RelWithDebInfo -Target nirqoba`
  succeeded; `nirqoba --version` reports `Nirqoba version 1.247-beta`.
- **Runtime unit tests:** `CryptoRuntimeTest` **21/21 passed**. Covers provider
  info, SHA-256/512, HMAC vectors (including empty key/data), HKDF RFC 5869
  vectors plus zero salt/info and 8160 maximum, AES-256-GCM NIST vectors,
  tamper and buffer checks, constant-time equality, CSPRNG validation and
  uniqueness, certificate fixtures (valid and negative), RSA-PSS vector and
  malformed/weak-key rejection, key generate/import/export/use,
  non-exportable keys, key-bound HMAC/AEAD, derivation and TTL bound, immediate
  expiry, import bounds, rotation, concurrent revoke/destroy and destroy
  waiting for in-flight operations.
- **Focused S4 integration:** **14/14 passed**:
  `std_crypto_primitives`, `std_crypto_keys`, `std_crypto_secure_memory`,
  `std_crypto_bounds_negative`, `std_crypto_rsa_pss`,
  `std_crypto_certificate_negative`, `std_random_secure`, `std_tls_api`,
  `std_tls_policy`, `nve_capability_runtime_tls`,
  `nve_capability_runtime_tls_verify`, `nve_crypto_random_secret_advisory`,
  `nve_crypto_random_secret_flow`, `nve_crypto_key_export_secret_flow`.
- **S3 and capability regression:** filter
  `nve_secret_|nve_capability_runtime` **111/111 passed**, confirming S3
  secret ownership/secure-memory behavior and existing runtime capability
  behavior remain intact after the S4 secret bridge and TLS authority
  addition.
- **IR/machine-code inspection:** `benchmarks/crypto/run_ir_check.py` passed
  for both `-O2` and `-O2 --ipo=aggressive`. It checks generated IR and
  machine object relocations for a program performing key generate -> HMAC ->
  destroy -> post-destroy HMAC -> secure allocate/copy/zero/release. Key
  lifecycle calls remain present (generate 1, HMAC >= 1, destroy 2), secure
  allocate/zero/release remain present in allocate < zero < release order, and
  machine object relocations preserve the calls. Raw evidence is in
  `benchmarks/crypto/results-ir-1.247-beta.json`.
- **Independent fixtures/vectors:** RFC 4231 HMAC vectors, RFC 5869 HKDF
  vectors (including zero-length salt/info case), NIST AES-256-GCM vectors,
  committed test CA/server/wrong-host/expired/untrusted certificates, and a
  static RSA-PSS/SHA-256 SPKI/signature vector plus malformed and 1024-bit
  negative cases.

## Platform qualification

- **Qualified:** Windows x86_64 (`x86_64-pc-windows-msvc`), `RelWithDebInfo`
  build, Windows CNG/BCrypt + Crypt32 provider, Schannel TLS backend.
- **Not qualified:** Linux OpenSSL provider and TLS backend are source mirrors
  compiled in the Linux configuration only; no Linux runtime tests or
  performance numbers were produced in this milestone. Debug configuration is
  unsupported by design (pinned Release CRT / MLIR SDK). No other platform is
  claimed.

## Performance findings

Recorded by `benchmarks/crypto/run_benchmark.py` (`-O2` benchmark program,
Windows x64 RelWithDebInfo runtime, 3 timed runs after 1 warmup; median shown;
single-host values, not portable guarantees). Full raw metrics and workload
definitions are in `benchmarks/crypto/results-1.247-beta.json`.

| Workload | Result |
|---|---:|
| SHA-256, 32-byte message | 470.8 ns/op (64.8 MiB/s) |
| SHA-256, 1 MiB message | 197.3 MiB/s |
| SHA-256 streaming, 16 x 64 KiB chunks | 197.4 MiB/s |
| HMAC-SHA256, 32-byte message | 1299.95 ns/op (23.5 MiB/s) |
| HMAC-SHA256, 64 KiB message | 1900.0 MiB/s |
| HKDF-SHA256, 32-byte output | 2568.0 ns/op |
| HKDF-SHA256, 4096-byte output | 145.7 us/op (26.8 MiB/s) |
| AES-256-GCM seal, 32-byte plaintext | 1880.2 ns/op |
| AES-256-GCM open, 32-byte ciphertext | 2003.45 ns/op |
| AES-256-GCM seal, 64 KiB plaintext | 51.1 us/op (1222.9 MiB/s) |
| AES-256-GCM open, 64 KiB ciphertext | 86.6 us/op (721.5 MiB/s) |
| CSPRNG, 32 bytes per call (includes list allocation) | 204.8 ns/op |
| CSPRNG, 4096 bytes per call (includes list allocation) | 1602.0 ns/op (2438.4 MiB/s) |
| Key-bound HMAC-SHA256, 32-byte message | 1275.4 ns/op |
| Key-bound AES-256-GCM seal, 32-byte plaintext | 2053.7 ns/op |
| Key generate + destroy (AES-256-GCM, non-exportable) | 511.0 ns/op |
| RSA-PSS/SHA-256 verification (2048-bit key) | 72.1 us/op |
| Verified TLS handshake + close (literal `127.0.0.1:19443`) | 21.9 ms/op |
| Verified TLS handshake + small GET /hello + close | 20.8 ms/op |

Observations: one-shot small-message crypto operations are dominated by the
std API/Result allocation and provider setup (e.g., HMAC-SHA256 32 B is ~1.3 us
while 64 KiB reaches ~1.9 GiB/s, and HKDF large-output throughput is lower than
bulk HMAC because each expand block allocates and runs HMAC separately).
Streaming SHA-256 matches the one-shot bulk rate (~197 MiB/s) and avoids
holding the full input in one buffer. CSPRNG wrapper timing includes `List`
allocation; bulk requests amortize allocation and reach multi-GiB/s. Key
generate/destroy is sub-microsecond for the provider key registry because the
key material stays in provider-backed storage. TLS measurements used the
certificate's `127.0.0.1` IP SAN to isolate handshake cost from hostname
resolution; hostname resolution cost is not included in those numbers. RSA-PSS
verification and TLS handshakes show higher run-to-run variance from the host
and provider. No ordinary-code runtime overhead is added by S4 crypto when the
APIs are not called; IR/machine checks confirmed security-critical cleanup
calls survive optimization.

## Remaining limitations

- Linux provider/TLS implementation is source-mirrored only and unqualified.
- Zeroization is best-effort and cannot erase copies in registers, stack
  spills, compiler temporaries, caller lists, provider-internal copies,
  external backups or hardware.
- No universal erasure, automatic memory encryption, constant-time execution,
  side-channel/fault protection, password-hashing API or application-level
  secure-channel protocol is added. TLS is the supported secure transport;
  key-bound AEAD requires the application to define framing, nonce allocation,
  replay protection and rotation.
- `secret.copy_bytes` requires a caller-owned S3 secure buffer and leaves the
  ordinary source list outside the secure allocation; exporting directly from
  the key registry into a language secure buffer is not provided.
- No CRL/OCSP configuration guarantee, no client-certificate/mTLS API addition,
  no TLS server API, and no hardware-backed key guarantee beyond provider
  capabilities.
- OS entropy-source outage and provider-unavailability failure branches were
  not fault-injected in tests; invalid inputs and bounds are tested. Unsupported
  algorithms/providers fail closed by explicit status return and are not
  silently mapped to a weaker path.
- Single-host benchmark numbers are relative observations, not portable
  performance guarantees.
