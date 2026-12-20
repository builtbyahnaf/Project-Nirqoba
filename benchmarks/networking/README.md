# Networking Benchmark

This directory measures the V2 Micro-Phase 7 networking stack over controlled
loopback endpoints. It is reproducible, uses only the existing compiler and
standard library plus Python's standard library for local test servers, and
adds no external runtime dependency. Results are machine-dependent observations,
not a portable performance contract.

## Run

```powershell
python benchmarks/networking/run_benchmark.py
```

Options:

- `--compiler PATH` - compiler path (default `build/msvc-dev/bin/nirqoba.exe`)
- `--out PATH` - results JSON path (default `benchmarks/networking/results.json`)

The runner starts two local servers and always terminates them in a `finally`
block:

1. `benchmarks/networking/server.py` - raw TCP echo on `127.0.0.1:19200` and
   UDP echo on `127.0.0.1:19201`.
2. `tests/tools/networking/test_servers.py` - HTTP on `127.0.0.1:19180` and
   verified HTTPS on `127.0.0.1:19443`, using the committed test certificate
   fixtures (`tests/integration/fixtures/networking/certs`).

It then compiles and runs `main.nrqba` with the compiler's `run` command and
`--module-path` entries for `lib/std` and `lib/std/collections`, parses the
program's integer metric pairs, validates `warm_ok`, `download_file_size_ok`,
`upload_setup_ok`, and `cleanup_ok`, and writes `results.json` with compiler
version, build configuration, OS/CPU/Python metadata, workload definitions,
raw metrics, and derived averages/throughputs.

## Workloads and payload sizes

| Workload | Endpoint | Payload and method |
|---|---|---|
| TCP small-message latency | TCP echo `19200` | 500 request/response rounds of 64 bytes each on one connection; write then read 64 bytes |
| TCP large transfer | TCP echo `19200` | 1 MiB echoed in sixteen 64 KiB write-then-read chunks |
| TCP streamed transfer | TCP echo `19200` | 4 MiB echoed in sixty-four 64 KiB write-then-read chunks |
| UDP throughput | UDP echo `19201` | 2,000 echoed datagrams of 1,200 bytes each |
| TLS handshake latency | HTTPS `19443` | 20 verified TLS connections (`127.0.0.1`, custom CA); each sends one HTTP GET head and closes |
| HTTP request throughput | HTTP `19180` | 100 sequential `GET /hello` requests, one connection per request |
| HTTPS request latency | HTTPS `19443` | 20 sequential verified `GET /hello` requests, one connection per request |
| Streaming download | HTTP `19180` | 4 MiB `/large?size=4194304` written to a temporary file with `http.download_to_file` |
| Streaming upload | HTTP `19180` | 4 MiB temporary file sent with `set_body_file` to `/sink` in 16 KiB chunks |
| Streaming memory probe | HTTP `19180` | 4 MiB `/large?size=4194304` read in 16 KiB chunks with `http.open`; process working set sampled before, after each chunk, and after finish using `nrq_system_used_bytes()` |

TCP chunks use interleaved write-then-read: the echo server sends each received
chunk back before the client writes the next, avoiding socket-buffer deadlock
and measuring round-trip streaming throughput. HTTP and HTTPS create a new TCP
connection per request because this release does not implement connection
reuse. The HTTPS endpoints are verified with the test CA; verification is never
disabled.

## Measured baseline

Recorded by `results.json` on 2026-12-20T21:34:04Z (UTC):

- Compiler: `build/msvc-dev/bin/nirqoba.exe` (`Nirqoba version 1.018-beta`)
- Configuration: `RelWithDebInfo` (benchmark uses the compiler's default `run`
  optimization pipeline)
- Compiler backend: LLVM/MLIR 23.1.4, target `x86_64-pc-windows-msvc`
- Platform: `win32`, Windows 11, AMD64
- CPU: `Intel64 Family 6 Model 154 Stepping 4, GenuineIntel`, 12 logical CPUs
- Python: 3.12.7

### Latency and throughput

| Workload | Iterations / bytes | Total time (ms) | Average / throughput |
|---|---:|---:|---:|
| TCP small-message round trip | 500 rounds x 64 B | 23.641 | 47.282 us/round |
| TCP large echo | 1 MiB | 1.460 | 684.932 MiB/s |
| TCP streamed echo | 4 MiB (64 x 64 KiB) | 6.444 | 620.732 MiB/s |
| UDP echo | 2,000 x 1,200 B | 135.181 | 16.932 MiB/s |
| TLS handshake + request head | 20 connections | 463.350 | 23.168 ms/handshake |
| HTTP GET /hello | 100 requests | 749.801 | 7.498 ms/request, 133.369 req/s |
| HTTPS GET /hello | 20 requests | 447.114 | 22.356 ms/request, 44.731 req/s |
| Streaming download | 4 MiB | 44.803 | 89.280 MiB/s |
| Streaming upload | 4 MiB | 17.366 | 230.335 MiB/s |

### Working-set observations

| Phase | Before (bytes) | After / peak (bytes) | Delta (bytes) |
|---|---:|---:|---:|
| `download_to_file` 4 MiB | 14,987,264 | 15,003,648 after | +16,384 |
| `HttpStream.read_chunk` 4 MiB probe | 15,003,648 | 15,003,648 peak, 15,003,648 after | 0 peak delta |
| `set_body_file` 4 MiB upload | 15,147,008 | 15,147,008 after | 0 |

Run-to-run variance on this machine is significant for loopback and Python-
server workloads. A second run immediately after produced TCP small 45.720 us,
TCP large 647.668 MiB/s, TCP streamed 712.885 MiB/s, UDP 24.212 MiB/s, TLS
handshake 21.471 ms, HTTP 115.978 req/s, HTTPS 53.281 req/s, download
120.016 MiB/s, upload 306.185 MiB/s, and zero download/upload/stream peak
working-set deltas. Treat both runs as observations, not thresholds.

An earlier pre-bump baseline captured with the `1.014-beta` compiler label on
an otherwise idle machine reported substantially faster TCP/UDP echo (25.964
us small round trip, 1,044.932 MiB/s large echo, 40.895 MiB/s UDP) and slower
HTTP/file transfers; the spread confirms that host power state, Python server
scheduling, and OS caching affect absolute loopback values. Keep the machine
state and load consistent when comparing runs.

The working-set values are OS snapshots (`nrq_system_used_bytes`, Windows
working-set estimate) and can stay flat because the allocator keeps committed
pages and the OS updates working-set counters coarsely. They are supporting
observations, not a bound on total process footprint or peak memory; the
bounded-buffer design is documented in `docs/networking.md`.

## Known limitations

- All endpoints are local loopback; results exclude WAN latency, packet loss,
  public TLS certificate chains, DNS latency, and proxy behavior.
- Python's threaded test servers can bottleneck throughput, especially HTTP
  requests and streaming throughput; numbers reflect the whole loop including
  the test servers and are not pure socket/loopback ceilings.
- TCP chunking is request-response echo; unidirectional bulk send and upload
  without an echo would measure different numbers.
- HTTP/HTTPS use a fresh connection per request (no keep-alive reuse).
- `nrq_system_used_bytes()` is a snapshot estimate and does not capture peak
  working set during a blocking call. The streaming probe samples between
  16 KiB chunks.
- The benchmark binary reports the compiler version at run time. The recorded
  baseline was captured with the `1.018-beta` compiler; rerun it after any
  change that could affect networking performance.
- Loopback timings vary noticeably between runs on this host (see the two
  1.018-beta runs above); use repeated runs or medians for any comparison.
- Linux and macOS networking are not validated in this phase, so no
  cross-platform benchmark claim is made.
