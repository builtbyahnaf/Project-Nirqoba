# S4 cryptography and secure-communication benchmark (`1.247-beta`)

`run_benchmark.py` builds `main.nrqba` with the current compiler in `-O2`
using the RelWithDebInfo runtime and Windows CNG/BCrypt provider, then records
timings for hashing, HMAC, HKDF, AES-256-GCM, CSPRNG, key-bound operations,
key generation/destruction, RSA-PSS verification and verified TLS handshakes
and small requests against the local test server on `127.0.0.1:19443` (the
fixture certificate includes the IP SAN, which isolates TLS handshake cost from
hostname resolution).

## Method

- One warmup execution is discarded; three timed executions are recorded and
  the median total time is reported.
- Each workload prints total microseconds, rounds and bytes processed between
  paired lines. Throughput and per-operation latency are derived from those
  values.
- Small-message and streaming/large-input workloads are separate entries.
- CSPRNG timings include the ordinary `List<uint8>` allocation used by the
  std API. Key-bound workloads use a non-exportable provider-backed key.
- TLS measurements require the test fixtures under
  `tests/integration/fixtures/networking/certs` and the local test server
  started by the runner. No external network access is used.
- The numbers are single-host measurements for relative comparison, not a
  portable performance guarantee. Only Windows x64 with the Windows CNG
  provider is qualified; Linux OpenSSL timings are not measured or claimed.

Run:

```text
python benchmarks/crypto/run_benchmark.py
```

The recorded milestone result is `results-1.247-beta.json`.
