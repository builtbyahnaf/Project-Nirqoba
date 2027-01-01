# Runtime Platform Security and Privilege Boundaries (`1.283-beta`)

The S10 platform-security ABI is declared in
`runtime/include/nirqoba/runtime/platform_security.h`. It mediates a narrow,
explicit set of operating-system security operations on Windows and fails
closed with `-NRQ_PLATFORM_ERR_UNSUPPORTED` everywhere else. It complements
S2 capability mediation, S5 audit, S7 execution isolation, S8 secure IPC and S9
resilience; it does not replace them.

Windows x64 `RelWithDebInfo` is the only qualified implementation. The
non-Windows backend (`runtime/src/platform_security_unsupported.cpp`) reports
`nrq_platform_security_available() == 0`, zero guarantees, platform name
`"linux-unsupported"` (or `"unsupported"`) and returns
`-NRQ_PLATFORM_ERR_UNSUPPORTED` for every operation. It is compiled into the
Linux build list as an explicit boundary, not as an emulation; Linux is not
compiled or tested for S10 on the Windows host and no Linux enforcement is
claimed.

## 1. Common conventions

- All functions use C linkage (`extern "C"`).
- Success is `0`; failures are negative `NRQ_PLATFORM_ERR_*` values:
  `INVALID=1`, `UNSUPPORTED=2`, `DENIED=3`, `POLICY=4`, `STATE=5`,
  `AUDIT=6`, `STALE=7`, `REPARSE=8` and `UNSAFE_ENV=9`. Process creation
  returns positive native status codes for launch failures, matching
  `nrq_process_spawn`.
- Handles are opaque pointers to runtime-owned objects resolved through live
  registries. A stale, arbitrary or freed pointer is rejected with
  `-DENIED` (or `-STALE` where a process instance is known to have ended)
  and never dereferenced. `nrq_platform_token_free` and
  `nrq_platform_file_free` are idempotent for unknown handles.
- Struct outputs require the runtime-filled `struct_size`. Identity structs
  carry PID, process creation time, image file identity, image size, executable
  hash, image hash and user SID; a PID alone is never accepted as an identity.
- `nrq_platform_security_guarantees()` returns the OS-enforced mechanisms
  actually used by the compiled implementation; it is not a list of aspirational
  features. Query `nrq_platform_security_platform()` and
  `nrq_platform_security_platform_name()` for the current build.

## 2. Architecture

The implementation is split by concern under `runtime/src/`:

- `platform_security_internal.h`: shared policy representation, feature
  queries, environment classifiers and audit bridge.
- `platform_security_common.cpp`: policy create/free/set/require/validate,
  effective/unavailable mask queries, policy description, environment-name
  classifiers and stable name helpers. Platform-independent.
- `platform_security_windows.cpp`: platform queries, identity capture and
  revalidation, token duplication/restriction/query/privilege removal, and the
  native launch-token helper used by secure process creation.
- `platform_security_file_windows.cpp`: handle-based file identity, secure
  opens, verified opens, traversal/device/reparse checks, temporary-file
  ownership and path validation.
- `process_windows.cpp`: process registry ownership, secure child creation
  (`nrq_platform_process_spawn`), combined S7+S10 launch
  (`nrq_platform_process_spawn_isolated`), environment filtering, strict
  handle inheritance and identity-from-process queries.
- `platform_security_unsupported.cpp`: explicit fail-closed non-Windows ABI.

## 3. Policy and fail-closed features

`NrqPlatformPolicy` is an opaque object holding an `enabled` mask and a
`required` mask of `NRQ_PLATFORM_FEATURE_*` bits:

- `RESTRICTED_TOKEN`: launch under a restricted token created with
  `CreateRestrictedToken` and `DISABLE_MAX_PRIVILEGE | LUA_TOKEN`, using the
  caller's user SID as the restricting SID.
- `LOW_INTEGRITY`: set the launch token mandatory integrity label to Low.
- `STRIP_SENSITIVE_ENV`: remove credential-like variable names from the
  inherited base environment and deny attempts to re-add them through the
  command.
- `CLEAR_ENV`: do not inherit the parent environment; only explicitly set
  command variables are passed.
- `REQUIRE_ABS_IMAGE`: require an absolute executable image path (resolved and
  passed explicitly as the Win32 application name).
- `STRICT_HANDLE_LIST`: pass only the required stdio handles through an
  explicit `PROC_THREAD_ATTRIBUTE_HANDLE_LIST`.

Defaults request no optional mechanism. `nrq_platform_policy_effective()`
reports requested, effective and required masks; the effective mask is
`requested & supported`. An unknown feature bit or a required feature that the
compiled implementation cannot enforce fails policy validation closed with
`-NRQ_PLATFORM_ERR_UNSUPPORTED` (unknown bits fail with
`-NRQ_PLATFORM_ERR_POLICY`). The Windows x64 build supports all six features.

## 4. Process identity

`NrqPlatformIdentity` is an OS-observed identity captured from a live process
handle:

- PID and process creation time (`GetProcessTimes`);
- executable path hash (`QueryFullProcessImageNameW` + SHA-256);
- image file identity (volume serial, file index, image size) and image
  content SHA-256;
- user SID string and integrity-level classification, plus elevation flag.

`nrq_platform_identity_self` and `nrq_platform_identity_query` capture the
current process or a PID. `nrq_platform_identity_from_process` resolves a
runtime-owned process handle from the live process registry and returns the
identity without trusting a caller-supplied PID. Exited, unknown or freed
handles are rejected (`-STALE`/`-DENIED`).

`nrq_platform_identity_revalidate` reopens the live PID and requires the
creation time, image identity, image hashes and user to match the captured
identity. PID reuse, image replacement or termination returns
`-STALE`; an unopenable process returns `-DENIED`. The S10 tests also mutate
individual identity fields to verify each field participates in equality.
Identity is not cached across operations and is never inferred from PID alone.

