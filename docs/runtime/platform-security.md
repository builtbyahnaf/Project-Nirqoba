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

## 5. Tokens and privileges

`nrq_platform_token_current` duplicates the current process token into a
runtime-owned handle. `nrq_platform_token_duplicate` duplicates an existing
token with the requested access. `nrq_platform_token_restrict` creates a
restricted token (`DISABLE_MAX_PRIVILEGE | LUA_TOKEN`, current user SID as the
restricting SID) and, when `LOW_INTEGRITY` is requested, sets the Low
mandatory integrity label on the new token; the source token is unchanged.
`nrq_platform_token_query` reports restricted/elevated/low-integrity flags,
integrity classification, privilege count and group count.
`nrq_platform_token_remove_privilege` removes a named privilege from a mutable
duplicated token and reports whether it changed. Freeing a token handle never
closes the process's original token.

## 6. Secure process creation

`nrq_platform_process_spawn(command, policy, out_process)` reuses the existing
`NrqProcessCommand` builder and the existing pipe/stdio, waiting and cleanup
machinery in `process_windows.cpp`, adding the S10 policy boundary:

- policy validation happens before any child, job or pipe is created;
- a required-audit delivery failure before launch fails closed with
  `-NRQ_PLATFORM_ERR_AUDIT`;
- the image path is resolved to and passed explicitly as an absolute path and
  reparse components or non-regular images are rejected;
- environment inheritance follows the command and policy; with
  `CLEAR_ENV` the parent environment is not inherited, and with
  `STRIP_SENSITIVE_ENV` sensitive names are removed and re-adding them through
  the command is denied;
- optional restricted/low-integrity token creation is applied before launch;
- stdio handles are passed through an explicit inheritance list; unrelated
  parent handles are excluded.

On success the returned process records the applied feature mask and whether a
restricted token was used, queryable through
`nrq_platform_process_applied_features` and
`nrq_platform_process_is_restricted`. On failure no child remains and the
out pointer is null. The existing `nrq_process_*` APIs keep their historical
behaviour; only the S10 APIs and the S2 capability wrapper apply a platform
policy.

`nrq_platform_process_spawn_isolated(command, platform_policy,
isolation_policy, out_process)` combines S7 isolation and S10 policy in one
launch. Both policies are validated before any child or job is created; either
failure leaves no child and returns that layer's error. The single launch uses
the S7 job object, limits, watchdog and output caps together with the S10 token,
image, environment and handle-list restrictions.

## 7. Environment isolation

`nrq_platform_environment_name_is_sensitive` and
`nrq_platform_environment_name_is_loader` classify variable names with ASCII
case-insensitive matching. Sensitive classification covers credential-like
names (password, secret, token, key, credential, auth and similar); loader
classification covers dynamic-loader control variables. Classification is used
only for filtering and diagnostics and never reveals values. Audit records
report only counts or stable labels, never variable values.

## 8. Filesystem and temporary-file boundaries

`nrq_platform_file_open_secure` performs a handle-based open:

- rejects NUL, empty paths, `..` traversal components and device paths;
- rejects reparse points in any existing path component and on the opened
  handle;
- rejects directories and, when requested, non-regular files;
- opens with `FILE_FLAG_OPEN_REPARSE_POINT`, read-only sharing
  (`FILE_SHARE_READ`), and read/write access as requested;
- returns both the open handle and the identity captured from that handle
  (volume serial, file index, size, attributes, last-write time).

`nrq_platform_file_open_verified` reopens a path and succeeds only when the
handle identity matches an expected identity captured earlier, preventing
path-substitution races between check and use. `nrq_platform_file_identity`
reads identity from a live handle; `nrq_platform_file_identity_path` captures
it through a secure open. Read/write operate on the handle, and
`nrq_platform_file_duplicate` supports controllably inheritable duplicates
with `nrq_platform_file_is_inheritable` reporting the flag.

`nrq_platform_temp_file_create(directory, flags, out_file, out_path_utf8,
capacity)` generates a cryptographically random name in the requested
directory (or the system temp directory), creates it with `CREATE_NEW` so an
existing file is never reused, and marks it delete-pending through
`FileDispositionInfo`. While any handle to the file is open the path cannot be
reopened by name; the file is deleted when the last handle closes or the
process exits. The path is still returned to the caller for diagnostics. The
directory must exist, be a directory and not be a reparse point.

`nrq_platform_path_validate` offers a lexical check for callers that need one
before opening; it rejects NUL, traversal components and, when requested,
reparse points in existing components. It is advisory for path strings; the
handle-based opens are the actual boundary.

## 9. Integration with existing layers

- **S2 capabilities:** `process.run.secure` maps to capability
  `process.exec` and adds
  `nrq_cap_process_run_secure(handle, program, platform_policy,
  isolation_policy, out_exit_code, out_stdout, out_stderr)`. The platform
  policy is mandatory, the isolation policy is optional, the authority is bound
  to the exact program string, and the live lease is polled while the child
  runs. Revocation, release or expiry terminates the runtime-owned process
  tree and returns the negative authority code without exposing output. The
  compiler runtime-operation catalog recognizes `process.run.secure` and
  `process.run.isolated`.
- **S5 audit:** sixteen `runtime.platform_*` catalog names are registered.
  Fourteen are emitted through the trusted runtime path with stable operation
  names, hashed or fixed resources and no secrets; `runtime.platform_cleanup`
  and `runtime.platform_corruption_detected` are reserved catalog-only names
  without emitters. Required audit mode fails closed for protected operations
  (token creation, secure launch, file open and identity capture) with
  `-NRQ_PLATFORM_ERR_AUDIT`.
- **S7 isolation:** combined launch through
  `nrq_platform_process_spawn_isolated`; neither layer is weakened by the
  other, and both validate before any child exists.
- **S8 secure IPC:** S10 provides the OS identity/privilege primitives used for
  process boundaries; S8 transport, session and delegation guarantees are
  unchanged.
- **S9 resilience:** platform denials return stable negative codes that can be
  classified by S9 recovery/authority gates; S10 adds no automatic retry or
  recovery of privileged operations.

## 10. Platform qualification and limits

- **Qualified:** Windows x86_64 `RelWithDebInfo` only.
- **Unqualified/non-Windows:** every S10 operation returns
  `-NRQ_PLATFORM_ERR_UNSUPPORTED`; `available() == 0` and guarantees are
  zero. No partial Linux/macOS emulation exists.
- **Not a sandbox:** S10 applies specific OS mechanisms (restricted or
  low-integrity tokens, explicit image and handle lists, environment filtering,
  reparse-safe handle opens, delete-pending temp files). It does not create a
  complete filesystem, network or kernel sandbox, and it makes no claim against
  administrators, `LocalSystem`, a compromised host, same-user process-memory
  access or a malicious image the user explicitly launches.
- **Identity limits:** revalidation is a point-in-time check; a process that
  exits or is replaced after a successful check is not prevented by identity
  alone. Identity hashes are computed at capture/revalidation time.
- **Filesystem limits:** reparse rejection is based on the components observed
  during the call; it is not a general-purpose path jail. Delete-pending
  temporary files remain inaccessible by name but still consume storage until
  the last handle closes.
- **Token limits:** privilege removal is limited to named privileges present
  on a duplicated token; integrity levels use Windows mandatory labels. S10
  does not add a policy engine, privilege escalation prevention for
  administrator callers, or protection from a compromised runtime binary.
- **Performance:** ordinary `nrq_process_*` launches do not run S10 checks.
  S10 checks run only when a platform policy is explicitly supplied, and
  identity verification is not repeated in the background or cached beyond the
  operation. No new S10 benchmark was added for `1.283-beta`; see
  `reports/nve-1.283-beta.md` for the validation record.

### S12 hardening (`1.289-beta`)

- Per-handle platform file operations are serialized against concurrent close
  and free using a per-entry lock; the shared handle keeps the entry alive but
  does not by itself protect its fields. Token handle operations are likewise
  serialized against free, and null SID pointer results from token queries are
  rejected before dereference.
- Identity and path namespace handling rejects reparse targets where required;
  audit storage and supply-chain source roots apply the same rule. Local audit
  files remain tamper-evident, not independently anchored or tamper-proof, and
  audit events remain evidence rather than enforcement.
- Platform qualification is unchanged: Windows x86_64 `RelWithDebInfo` only;
  non-Windows remains unsupported and unqualified. No new benchmark was added.
