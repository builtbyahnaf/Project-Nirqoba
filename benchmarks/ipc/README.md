# Secure IPC Benchmark (S8, `1.276-beta`)

This benchmark measures material S8 secure IPC paths on Windows x64
`RelWithDebInfo`. It uses the real protocol codec and the real Windows named
pipe transport with authenticated handshakes.

## Scenarios

- `protocol_crypto`
  - `header_encode_decode`: canonical 44-byte header encode and decode
    (1,000,000 iterations).
  - `frame_hmac_sha256`: HMAC-SHA256 over a 44-byte header plus 1024-byte
    payload using a session key (20,000 iterations).
  - `handshake_server_proof`: transcript construction and HMAC server proof
    (2,000 iterations).
  - `session_key_derivation_hkdf`: SHA-256 salt, HKDF-SHA256 64-byte key
    derivation, session ID derivation and temporary buffer zeroing
    (1,000 iterations).
  - `replay_guard_check_advance`: strict sequence/epoch check and advance
    (1,000,000 iterations).
  - `delegation_write_codec`: encode and decode a delegated write with a
    1024-byte body (10,000 iterations).
- `session_handshake`: eighty fresh authenticated sessions over one listening
  endpoint. The timer covers the client connect thread release plus the full
  accept/handshake completion. Report p50, p95 and p99 in milliseconds.
- `messages_1k`: 4096 authenticated DATA messages of 1024 bytes from client
  send to server receive, after an untimed handshake. Reports the median
  per-message cost and message rate.
- `messages_64k`: 512 authenticated DATA messages of 65536 bytes (maximum
  payload), same method.

All scenarios verify their results; the process exits non-zero if any check
fails. The benchmark writes JSON to stdout and creates no persistent files.
Pipe endpoints are named per process ID and are released on exit.

## Build and run

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 `
  -Configuration RelWithDebInfo -Target nirqoba_ipc_bench
& .\build\msvc-dev\benchmarks\ipc\nirqoba_ipc_bench.exe
```

The checked-in `results-1.276-beta.json` was produced with the command above on
the qualification host. Single-host observations are for relative comparison,
not portable performance guarantees.

## Recorded results (`1.276-beta`)

- Header encode+decode: ~12.7 ns/op.
- HMAC-SHA256 frame MAC (1024-byte payload): ~1.73 us/op.
- Handshake server proof: ~3.22 us/op.
- HKDF session key derivation: ~10.3 us/op.
- Replay guard check+advance: ~3.6 ns/op.
- Delegation write codec (1024-byte body): ~1.01 us/op.
- Authenticated handshake latency: p50 ~0.25 ms, p95 ~0.73 ms, p99 ~1.15 ms.
- 1 KiB messages: ~9.2 us/message, ~108,000 messages/second.
- 64 KiB messages: ~161 us/message, ~6,200 messages/second.

The complete measured values are in `results-1.276-beta.json`.

## Limits

Windows x64 RelWithDebInfo is the only measured platform. The Linux transport
is source-only and unqualified. Measurements include the host scheduler,
pipe buffering, S4 provider costs and standard-library/runtime overhead; they
are not an upper bound for all machines. S8 provides integrity and
authenticity only, so there is no encryption cost in these numbers.
