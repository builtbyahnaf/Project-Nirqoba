# Explicit Runtime Capability API (`1.234-beta`)

This document describes the user-facing API for NVE Phase S2 explicit runtime
capability enforcement. It extends the existing compile-time capability model
(`@capability`, `@requires`, `Capability` tokens) with an opt-in runtime
authority path. It does not replace or fork that model.

## 1. Two explicit paths

- **Static capability path (unchanged, default):** existing `@capability`
  ceilings, `@requires` annotations, tokens, attenuation and revocation stay
  compile-time only. They emit no runtime guard, registry lookup or hidden
  metadata. Static-only programs incur zero runtime capability overhead.
- **Runtime capability path (explicit):** the program obtains a
  `capability.RuntimeCapability` handle and passes it to a mediated
  standard-library operation. The runtime validates the handle's registry
  entry, operation, resource, lease and revocation state at the operation
  boundary. There is no silent fallback to the static-only path or to an
  unprotected operation.

This is an enforcement layer for the reviewed mediated operations below, not a
sandbox and not a whole-program security guarantee. Code that accesses files,
environment, network, processes or native libraries outside the mediated APIs
is not constrained by this layer.

## 2. Runtime policy selection

| Mode | Behavior |
|---|---|
| `optional` (default) | Static-only protected operations remain allowed and zero-overhead. Source may explicitly select runtime mediation with `RuntimeCapability`. |
| `require` | Every protected catalog operation must use its runtime-mediated variant. Static-only catalog calls, FFI boundaries and unresolved indirect calls fail compilation with `NRQ3072` instead of silently downgrading. Targets without a qualified runtime capability implementation fail closed with `NRQ3073`. |

Precedence (highest to lowest):

1. Command line `--capability-runtime=<optional|require>` (two-argument form
   also accepted).
2. Root project manifest:

   ```toml
   [capability]
   runtime = "require"   # or "optional"
   ```

3. Built-in default `optional`.

Unknown or missing flag values are command-line usage errors (exit 2). An
invalid manifest value fails manifest loading with `NRQ5011`. The capability
runtime policy is independent of `--nve-policy` (provenance advisories) and of
`NIRQOBA_NVE_CAPABILITIES` (deployment allow-list).

## 3. Runtime authority handles

```nrqba
import capability;
import fs;
import result;

let RuntimeCapability writer =
    capability.bind("fs.write_text", path, 5000 as int64);

switch (fs.write_text_runtime(writer, path, "data")) {
    case Result.Ok(bool ok): { print("written"); }
    case Result.Err(int code): { print(code); }
}
print(capability.status(writer));
print(capability.release(writer));
```

`capability.RuntimeCapability` is an opaque struct whose handle field is
private. User code cannot construct or modify the handle directly, and copied
values alias the same grant rather than duplicating authority.

### 3.1 Acquisition

- `capability.bind(operation, resource, ttl_ms) -> RuntimeCapability`
  acquires a grant for the exact runtime operation name and exact resource
  string.
  - `ttl_ms < 0`: no expiry.
  - `ttl_ms == 0`: expires immediately.
  - `ttl_ms > 0`: monotonic millisecond lease.
  - A handle is returned even when the grant is denied, invalid or unsupported;
    query `status` or rely on the mediated operation to fail closed with a
    negative error code.
- `capability.use runtime(token, operation, resource[, ttl_ms])` is the
  explicit runtime source form. It desugars to `capability.use_runtime` with
  TTL `-1` when omitted. The compiler requires `token`'s static authority to
  cover the capability mapped to the exact runtime operation name (for example
  `fs.read_text` requires `fs.read`), and the runtime independently checks the
  deployment allow-list. An unknown operation name is rejected with
  `NRQ3074`; a token whose static authority does not cover the mapped
  capability is rejected with `NRQ3063`.
- `capability.use_runtime(token, operation, resource, ttl_ms)` is the
  explicit call form produced by the sugar.

Runtime authority is obtained only through the registry. Integer tokens and raw
pointers are transport encodings, not authority:

- `capability.runtime_handle(authority) -> ptr void`: raw handle bridge used by
  shipped mediated wrappers. The runtime rejects any pointer it did not issue.
- `capability.from_handle(ptr void) -> RuntimeCapability`: recovers a handle
  for pointer-only handoff. No authority is created or broadened.
- `capability.runtime_token(authority) -> int64`: encodes the handle for APIs
  that accept only an integer payload, notably `thread.spawn`.
- `capability.from_token(int64) -> RuntimeCapability`: recovers a handle from
  a token. Forged, null or stale tokens decode to handles the registry rejects
  exactly like any other forged handle.

### 3.2 Lifecycle and attenuation

- `capability.status(authority) -> int`: `0` when active; otherwise a negative
  error code.
- `capability.attenuate_runtime(parent, operation, resource, ttl_ms) -> RuntimeCapability`:
  derives a narrower child with the same operation and resource. A different
  operation/resource or a child expiry later than the parent's lease is
  rejected. A child shares the parent's authority root, so revoking the parent
  revokes all attenuated children.
- `capability.revoke_runtime(authority) -> int`: revokes the authority root
  and every attenuated child. Operations that already began under the root
  complete; later operations fail with `-2` (revoked). Revoking a released
  tombstone returns `-10`.
- `capability.release(authority) -> int`: releases one handle and leaves a
  non-reusable tombstone so stale copies report `-10` (released) rather than
  aliasing a later grant. The first release returns `0`; releasing the same
  handle again returns `0`.
- `capability.runtime_supported() -> bool`: true only on a qualified runtime
  capability implementation (currently Windows x86_64). Elsewhere it returns
  `false`; explicit runtime operations fail closed with `-5` (unsupported).

Copying a `RuntimeCapability` copies the handle, not independent authority.
Refcounted shared ownership is controlled by the registry; release affects the
shared grant record. Closure and thread handoff must use the bridge APIs and a
capture-free `fn(raw: int) -> void` entry for `thread.spawn`; the token/pointer
alone confers nothing without a live registry grant.

## 4. Runtime operation catalog

Runtime operation names are exact strings. There is no implicit mapping from a
runtime operation name to an arbitrary capability string in source.

| Runtime operation | Required capability | Mediated stdlib API |
|---|---|---|
| `fs.read_text` | `fs.read` | `fs.read_text_runtime(authority, path)` |
| `fs.write_text` | `fs.write` | `fs.write_text_runtime(authority, path, content)` |
| `env.var` | `env.read` | `env.var_runtime(authority, name)` |
| `env.exists` | `env.read` | `env.exists_runtime(authority, name)` |
| `env.set` | `env.write` | `env.set_runtime(authority, name, value)` |
| `env.remove` | `env.write` | `env.remove_runtime(authority, name)` |
| `net.tcp_connect` | `net.connect` | `net.tcp_connect_runtime(authority, host, port, timeout_ms)` |
| `tls.connect` | `net.connect` | `tls.TlsStream.connect_runtime(authority, host, port, config)` |
| `process.run` | `process.exec` | `process.run_runtime(authority, program)` |
| `process.run.isolated` | `process.exec` | `process.run_isolated_runtime(authority, policy, program)` |

Each mediated API passes the authority handle into the runtime call adjacent to
the protected operation. A detached `status` check or a boolean result is not
an enforcement boundary.

## 5. Runtime semantics

- **Operation binding:** the grant names one exact operation and one exact
  resource. Calling a different operation returns `-6` (wrong operation);
  a different resource returns `-7` (wrong resource).
- **Resource identity / TOCTOU:** filesystem grants capture the target file
  identity at bind time (volume serial and file index on Windows). Read/write
  opens the file, verifies the identity on the same handle and returns `-9`
  (resource changed) on replacement, deletion or mismatch.
- **Leases:** expiry is monotonic and checked at operation start. An expired
  handle returns `-3`.
- **Revocation ordering:** operation start and revocation are linearized by the
  shared authority-root mutex. An operation that began before revocation
  completes; an operation that begins after revocation fails with `-2`.
- **Failure outputs:** on failure, mediated output pointers are left null and
  no partial authority is granted.
- **Process mediation:** `process.run` binds the exact program path/name and
  passes it to the process runtime. Arguments, environment, working directory
  and inherited handles are not constrained by this grant.
- **Isolated process mediation:** `process.run.isolated` binds the exact
  program string and launches through the S7 isolated path with the supplied
  isolation policy. Unlike the synchronous `process.run` call, the activation
  stays live while the child runs: the runtime polls the authority lease, and
  revoke, release or expiry terminates the isolated process tree, emits
  `runtime.isolation_capability_revoked` and returns the negative authority
  status. No capability handle is inherited by the child. The policy controls
  (limits, environment, launch roots) are enforced by the isolation boundary,
  not by the capability grant.
- **Network mediation:** `net.tcp_connect` and the TLS client operation
  `tls.connect` bind the exact `host:port` destination. A TLS authority is
  consumed by the same verified TLS connect implementation used by
  `TlsStream.connect`; verification is not weakened by runtime mediation.
  Authority, binding, lease and revocation failures return
  `TlsError.AuthorityDenied(code)` from `connect_runtime`, where `code` is the
  negative runtime capability error below. Listening/bind permissions and
  non-mediated network APIs are not covered.
- **Environment mediation:** grants bind the exact variable name and read or
  write class. Process-wide environment mutation is not thread-synchronized by
  the capability layer beyond the guarded operation.

## 6. Error codes

Negative return values are authority, binding, policy or resource failures;
positive values are operation-specific platform/network statuses.

| Code | Constant | Meaning |
|---|---|---|
| `-1` | `NRQ_CAP_ERR_DENIED` | Operation's capability is absent from the deployment allow-list |
| `-2` | `NRQ_CAP_ERR_REVOKED` | Grant or authority root revoked |
| `-3` | `NRQ_CAP_ERR_EXPIRED` | Lease expired |
| `-4` | `NRQ_CAP_ERR_INVALID` | Null/forged handle, invalid bind input, or invalid attenuation |
| `-5` | `NRQ_CAP_ERR_UNSUPPORTED` | Runtime capability implementation unavailable for this platform/target |
| `-6` | `NRQ_CAP_ERR_WRONG_OPERATION` | Handle bound to a different operation |
| `-7` | `NRQ_CAP_ERR_WRONG_RESOURCE` | Handle bound to a different resource |
| `-8` | `NRQ_CAP_ERR_CONFIG` | Internal allocation/configuration failure |
| `-9` | `NRQ_CAP_ERR_RESOURCE_CHANGED` | Filesystem target identity changed since bind |
| `-10` | `NRQ_CAP_ERR_RELEASED` | Handle was released (tombstone) |

## 7. Deployment allow-list

The runtime deployment allow-list is `NIRQOBA_NVE_CAPABILITIES`, a
comma-separated list of capability names such as `fs.read,fs.write`. It is read
once per process from the environment. A missing capability makes matching
`bind` calls enter the denied state (`-1`); it never upgrades authority.
Static capability declarations and compiler policy do not bypass this
deployment check.

## 8. Compiler diagnostics

| Code | Meaning |
|---|---|
| `NRQ3063` | Static capability mismatch (including a runtime sugar operation whose mapped capability is not covered by the token) |
| `NRQ3072` | Require mode rejects a static-only protected operation, FFI boundary or unresolved indirect call without a runtime-mediated path |
| `NRQ3073` | Require mode selected on a target without a qualified runtime capability implementation |
| `NRQ3074` | Reserved `nrq_cap_*` declaration/call outside shipped libraries, or invalid runtime sugar operation/runtime API use |

Reserved `nrq_cap_*` symbols are only permitted in shipped library code; user
code must call the `capability` and mediated standard-library wrappers.

## 9. Platform qualification and limits

- The runtime capability implementation, including runtime-mediated TLS
  connect, is qualified on **Windows x86_64** only. Non-Windows builds compile
  but `runtime_supported()` returns false and explicit runtime operations fail
  closed with `-5`/`NRQ3073` in require mode.
- Runtime enforcement covers the reviewed operation catalog above only.
  Device/sensor/actuator access, cryptographic key/protected storage, FFI/native
  boundaries, filesystem variants outside the mediated read/write APIs,
  network servers/listening, process arguments/environment/working-directory
  isolation and inherited handles are **not** mediated. Local cryptographic
  primitives, CSPRNG calls and key handles are provider-backed operations and
  do not require an S2 capability; a TLS connection that needs network
  authority uses `tls.connect` as listed above.
- Where in-process enforcement cannot constrain hostile native code, no
  isolation guarantee is provided. This layer is not a sandbox.
- Static-only capability code and ordinary code get no runtime capability
  guards or registry lookups. No silent upgrade/downgrade occurs; unsupported
  runtime guarantees fail closed.
- Runtime handles are process-local registry entries. They are not portable
  serialized credentials and must not be persisted or sent across process
  boundaries. Forged pointers/tokens are rejected by registry lookup.
- `RuntimeCapability` values copied across threads/callbacks share the same
  grant; closures handed to `thread.spawn` must be capture-free and receive the
  token as the second argument, then recover it with `from_token`.
