# NVE Phase 8.3 Capability Security Design (`1.202-beta`)

Starting baseline: `5c3c2294` (`1.197-beta`). Branch: `main`. Target:
Windows x64 (`x86_64-pc-windows-msvc`). This is the Phase 0 design record for
the capability-security milestone required by the NVE roadmap
(`project_context/NVE_ROADMAP_REVISED.md` section 8.3) and the capability
model in `project_context/SECURITY_ENGINEERING.md` Phase S4. It describes the
contracted design and its explicit limits; qualification evidence, measured
results and final status are recorded in `reports/nve-1.202-beta.md`.

## 1. Scope and design principles

Phase 8.3 adds an opt-in least-privilege capability model on top of the
existing Phase 6 provenance engine and the Phase 7 runtime NVE guard
architecture. It does **not** add a language keyword, a new storage class,
runtime taint tracking, a global permission registry or capability-specific
runtime metadata. Phase 8.4 (resources) and unrelated cross-platform work are
out of scope.

The design follows the established NVE principles:

- Ordinary code needs no annotation and is accepted unchanged: no annotation,
  no capability diagnostic, no hint, no guard, no metadata, no verification
  table entry. The capability checks are skipped unless the compilation opts
  in.
- Capability names are extensible strings, not grammar tokens. New resource
  categories (device, sensor, actuator, protected storage, ...) can be named
  in annotations and token checks without a parser change.
- Compile-time capabilities are statically checked wherever possible.
  Runtime enforcement is only ever produced by an explicit source-level
  `verify runtime` / `verify hybrid` clause and the existing NVE guard ABI;
  capability analysis itself never emits a guard or changes program
  semantics.
- Under the default `advisory` policy a confirmed capability problem produces
  an advisory security warning (`NRQ4111`); under `enforce`
  (`--nve-policy=enforce` or `[nve] policy = "enforce"`) the same finding is
  a compile error (`NRQ3063`). Precedence stays command line > project
  manifest > default. `--ignore-warnings` is presentation-only and never
  downgrades enforcement.
- The existing `capability("name")` predicate in `lib/std/nve.nrqba` and the
  `nrq_nve_capability` runtime allow-list remain the runtime enforcement
  mechanism. The compile-time capability declarations are not a sandbox and
  do not silently replace a runtime deployment decision.
- No universal security, sandboxing, OS-level isolation, complete
  attack-prevention or beyond-threat-model claim is made.

## 2. Capability names and the operation catalog

A capability name is a non-empty string naming one authority category, for
example `fs.read`, `fs.write`, `net.connect`, `net.listen`,
`process.exec`, `env.read`, `env.write`, `db.access`,
`secret.declassify`, `ffi.call`, `dynamic.code` and `call.unknown`.
Names are compared by exact, case-sensitive string equality. Unknown names in
an annotation are legal: they extend the model to application- or
deployment-defined authority (device, sensor, actuator, protected storage,
system configuration, ...) that has no modeled standard-library operation of
its own. No `NRQ3047`-style error is produced for a new name; `NRQ3047`
continues to belong only to the separate `@cfg(capability("..."))` target
catalog.

The compiler ships a fixed catalog mapping modeled standard-library operations
(contract names already present in the Phase 6 provenance catalog) to the
capability they consume. The catalog is an ordinary C++ table in
`compiler/lib/NVE/Provenance.cpp`; it adds no generated code and no runtime
check:

| Capability | Modeled operations (contract names) |
|---|---|
| `fs.read` | `fs.read_text`, `fs.read_bytes`, `fs.list_dir`, `fs.walk`, `fs.read_dir`, `fs.File_read_chunk`, `fs.open_file`, `fs.File_open`, `fs.File_open_existing`, `fs.exists`, `fs.is_file`, `fs.is_dir`, `fs.link_count`, `fs.metadata`, `fs.modified_time_ms`, `fs.file_type`, `fs.same_file`, `fs.copy_file`, file-path reads of `json.parse_file`, `tomlsupport.parse_file`/`load_file*`, `archive.open_archive`, `archive.list_archive_file`, `archive.ArchiveReader_open`, `archive.extract_archive_file`, `compression.gzip_decompress_file*`, `hash.*_file*`, `gpu_shader.load_shader_module_file`, `gpu_shader.read_shader_cache_file` |
| `fs.write` | `fs.write_text`, `fs.write_bytes`, `fs.write_atomic`, `fs.write_text_atomic`, `fs.append_text`, `fs.append_bytes`, `fs.remove_file`, `fs.remove_dir`, `fs.remove_dir_all`, `fs.create_dir`, `fs.create_dir_all`, `fs.create_temp_file`, `fs.create_temp_dir`, `fs.set_readonly`, `fs.truncate`, `fs.rename`, `fs.move_file`, `fs.copy_file`, `fs.File_write_text`, `fs.File_write_bytes`, `http.download_to_file`, `archive.ArchiveReader_extract_to`, `archive.recover_extraction`, `archive.ArchiveWriter_write_to_file`, `archive.ArchiveWriter_write_new_file`, `archive.extract_archive_file`, `archive.extract_archive_bytes`, `compression.gzip_compress_file*`, `gpu_shader.write_shader_source`, `gpu_shader.write_shader_cache_file` |
| `net.connect` | `net.TcpStream_connect`, `net.tcp_connect`, `net.tcp_connect_timeout`, `net.UdpSocket_send_to`, `net.UdpSocket_send_text_to`, `net.resolve`, `net.resolve_family`, `tls.connect`, `tls.connect_with_config`, `tls.TlsStream_connect`, `tls.TlsStream_connect_default`, `http.get`, `http.post_text`, `http.send`, `http.Client_send`, `http.open`, `http.open_with_client`, `http.HttpStream_open`, `http.download_to_file`, `http.upload_file` |
| `net.listen` | `net.TcpListener_bind`, `net.UdpSocket_bind`, `net.TcpListener_accept` |
| `process.exec` | `process.run`, `process.Command_new`, `process.Command_run`, `process.Command_spawn`, `process.Process_terminate`, `process.Process_terminate_tree` |
| `env.read` | `env.args`, `env.entries`, `env.var`, `env.get`, `env.exists` |
| `env.write` | `env.set`, `env.remove`, `env.exit` |
| `db.access` | all modeled `sqlite.*` database/statement operations |
| `secret.declassify` | `secret.declassify` |
| `dynamic.code` | `gpu_shader.compile_glsl_file`, `gpu_shader.compile_glsl_to_module` |
| `ffi.call` | every external C ABI call, including `extern "C"` declarations, C-ABI function pointers and FFI out-parameter writes |

Operations whose only effect is value transformation (strings, paths, URLs,
JSON/TOML accessors, containers, builders, hashing of memory, time, print and
console I/O) carry no capability requirement in this phase. Console output is
an explicit secret-disclosure boundary handled by Phase 8.2; ordinary output
is not treated as a privileged capability. Built-in secure memory allocation
remains governed by the Phase 8.1 memory-safety model. Any shipped standard
library function that is not in the provenance contract catalog is treated as
pure with respect to capabilities; that is a documented trust assumption
about the reviewed standard library, not a claim about arbitrary code.

Unresolved indirect calls and calls through a value whose target cannot be
resolved conservatively require `call.unknown`. Calls into unanalyzed
external code require `ffi.call`. Unknown external authority is therefore
never silently treated as authorized: the enclosing function and module must
declare the conservative capability, and an indirect call through a known
closure or known function reference is analyzed with that closure/function's
declared requirements instead.

## 3. Declaration syntax

Two annotations are added, using the existing `@` annotation form and string
arguments. No keyword is added.

### 3.1 Module authority ceiling

```nrqba
@capability("fs.read", "net.connect")
module app;
```

`@capability(...)` declares the maximum authority of the source file. It is
parsed before the `module` declaration (and before imports/declarations); the
list is the union of every `@capability` annotation in the file. It is
attached to the parsed `Program` (`Program::capability_ceiling()` /
`Program::has_capability_annotation()`). Argument expressions must be string
literals; an empty argument list is a parse error, duplicate names are
deduplicated, and the annotation has no runtime or linkage effect.

A module without `@capability` has an empty ceiling. Inside a capability-aware
compilation (section 3.3) that means it may not use, acquire or require any
capability. A module cannot gain a capability merely because the runtime
exposes the corresponding API.

### 3.2 Function requirements

```nrqba
@requires("fs.read")
string_owned function load(string path) { ... }
```

`@requires(...)` declares the capabilities a function needs from its callers.
It is accepted before a top-level function declaration and before a class,
impl, interface or trait method; the names are stored on the
`FunctionDecl` (`FunctionDecl::requires_capabilities()` /
`FunctionDecl::has_requires_annotation()`). Generic functions carry the
requirement to every monomorphized instance, and closures generated inside a
function inherit the enclosing function's requirements (and its exempt
status) at synthesis time. When a `@requires` annotation is followed by a
non-function declaration, the parser reports the same style of error as
`@repr(C)` does for a non-struct.

The semantic meaning is an effect requirement: the annotated function claims
it may use those capabilities, and every caller must itself be authorized for
them. Declaring a requirement does not grant anything.

### 3.3 Opt-in activation

Capability checking activates for a whole compilation when at least one
non-library program contains:

- a `@capability(...)` module annotation,
- a `@requires(...)` function annotation, or
- a call to the `capability.*` token API of section 4.

Otherwise the capability pass is skipped entirely: ordinary code produces no
capability diagnostics, no extra metadata and no runtime change. When the
compilation is capability-aware, the rules of section 5 apply to every
non-library function in every program of that compilation, including modules
that carry no annotation themselves (their ceiling and requirements are
empty).

## 4. Capability tokens, acquisition, attenuation and revocation

### 4.1 Token API

The opt-in token surface is the standard-library module
`lib/std/capability.nrqba`, imported with `import capability;` in the usual
module style. `Capability` is an opaque value type with a trivial runtime
representation; the four functions are recognized by the provenance catalog
in the same way `secret.*` is, so their runtime bodies stay identity or
trivial operations and add no guard, allocation or instrumentation:

| Function | Compile-time meaning |
|---|---|
| `capability.acquire(name) -> Capability` | Acquires a token carrying exactly the named capability. The operation itself requires the module/function to be authorized for `name` (section 5). |
| `capability.use(token, name) -> bool` | Checked use: requires the token's static authority set to include `name`; otherwise a capability finding is reported. Returns the constant boolean `true` on the analyzed path (runtime body returns `true`), so it is a compile-time checked use, not a runtime bypass. |
| `capability.attenuate(token, name) -> Capability` | Returns a token whose authority is the intersection of the input token's authority with `{name}`. Attenuation can only narrow; it can never add authority. |
| `capability.revoke(token) -> Capability` | Returns a token with an empty authority set. A revoked token remains a token, so later `use` is statically rejected rather than treated as unknown. |

No capability token is accepted by the modeled standard-library authority
operations (`fs.write_text`, `net.tcp_connect`, FFI, ...); those operations
are authorized by the module ceiling and function declarations. Tokens exist
for explicit delegation, narrowing and revocation between functions and
modules. Passing a token where an ordinary value is expected, or using an
ordinary value as a token, is rejected by the checked-use rule (the value is
not a token and its authority is unknown) rather than silently allowed.

### 4.2 Token provenance

Token authority is carried in the existing abstract `Provenance` value
(`compiler/include/nirqoba/NVE/Provenance.h`), not in runtime data:

- `bool capability_token` — the value is a capability token;
- `bool capability_unknown` — authority is unknown (external, unanalyzed
  indirect, or a join of token and non-token);
- `std::uint64_t capability_param_deps` — token authority comes from formal
  parameters (the same parameter-bit convention as `origin_deps`);
- `std::vector<std::string> capabilities` — sorted unique capability names
  the token statically carries.

The provenance algebra is extended so tokens survive ordinary data flow
without erasing or inventing authority:

- constant/source/unknown values carry no capability fields;
- a `Capability`-typed formal parameter carries `capability_token = true`,
  `capability_param_deps = 1 << index` and an empty name set; its authority
  is supplied by the actual argument when a summary is instantiated;
- `join_provenance` takes the **intersection** of the guaranteed
  capability sets (authority must be carried on every reaching path), ORs
  parameter dependencies so a use depending on either branch records a demand
  on the involved parameters, and marks authority unknown when a token is
  joined with a non-token or an unknown value; `same_provenance` compares the
  new fields;
- `transform_value`, `concat_values`, field/aggregate/container operations,
  closures and captures preserve the fields (authority follows the value);
  closures capture tokens the same way they capture secrets, and a closure
  parameter/return token is analyzed through the closure's summary;
- `instantiate_provenance` resolves parameter-dependent token authority
  from the actual arguments; an actual that is unknown, external or not a
  token yields `capability_unknown`;
- `acquire` produces a token with the single named capability;
  `attenuate` intersects the input set with the requested name (so the
  result can never exceed the input); `revoke` clears the set while keeping
  `capability_token`.

Standard-library calls keep their contract-driven provenance behavior;
tokens stored in structs, tuples, arrays, lists and fields flow through the
existing field-sensitive provenance rather than a parallel mechanism, so
aliases, copies, container append/get and cross-module calls behave like
other provenance values. Field extraction reads authority from the field;
aggregate construction and joins intersect the guaranteed authority of the
joined values (a token whose authority is only present on one branch does not
grant that capability), and a join with a non-token or unknown value sets
`capability_unknown`, which `use` rejects. A token whose static set contains
`c` therefore means every path that produced it guarantees a token acquired
for `c` (or narrowed to `c`); attenuation is the only operation that can
remove names, and the only narrowing it can perform.

### 4.3 Parameter and return delegation

When a function body invokes `capability.use(t, name)` where `t`'s authority
depends on a formal parameter (bits in `capability_param_deps`), the function
summary records a **parameter capability demand** for each involved parameter
index. At every analyzed call site the actual argument must be statically a
token whose authority set contains `name` and is not `capability_unknown`;
otherwise a capability finding is reported at the call. If the token's
authority depends on a parameter and the function is called with a concrete
token (the usual case after summary instantiation), the demand is resolved
from the actual through `instantiate_provenance` as well. Returned tokens
carry authority into the caller through `summary.return_value` and its
instantiation; a returned token whose authority depended on a parameter is
resolved from the actuals, and an unknown return authority stays unknown.

Closures are functions like any other for this purpose: a token captured by a
closure is carried through the capture/closure environment provenance already
tracked by the analyzer, and a token passed into or returned from a closure
is checked through the closure summary. Generated closure declarations have
no user annotation; they inherit the enclosing function's declared
requirements and exemption at synthesis time so closure-body operations are
checked against the same authority as the enclosing function.

## 5. Checking rules, propagation and call graph

Let `C(m)` be the module ceiling of module `m`, `R(f)` the declared
requirement set of function `f`, and `main` the program entry function.
"Entry" for the exemption below means a function named `main` or a
compiler-generated closure/thunk whose enclosing function is exempt.

The capability analysis runs inside the existing provenance engine as a
second dimension of the per-function analysis. Function summaries already
computed by `ensure_summary` carry return provenance, parameter effects and
obligations; the extended provenance carries token authority and the summary
records parameter capability demands. The pass consumes the same call graph
and reports each confirmed finding once per source location, sink operation
and capability name.

Rules:

1. **Declaration within ceiling.** For every function `f` in module `m`,
   `R(f) ⊆ C(m)`. A requirement outside the module ceiling is a finding at
   the function declaration ("declares @requires(...) but the module's
   @capability(...) ceiling does not include it"). This is the only place a
   module can be accused of escalation through a declaration.
2. **Operation authorization.** When a function `f` in module `m` performs a
   catalog operation requiring capability `c` (including a call to a
   user-defined function whose `R(g)` contains `c`), then:
   - `c ∈ C(m)` must hold; otherwise a finding at the operation/call site
     names the operation, the missing capability and the module ceiling;
   - if `f` is not an entry, `c ∈ R(f)` must hold; otherwise a finding at the
     operation/call site names the enclosing function and tells the author to
     add `@requires("c")`.
3. **Transitive propagation.** Because `R(g)` is checked at every call site of
   `g`, and `g`'s own body is checked against `R(g)`, a capability used
   transitively from `main` through `g1 -> g2 -> ...` must be declared on
   every intermediate non-entry function and present in every module ceiling
   along the chain. Recursion is handled by the same fixed-point summary
   mechanism and cannot add authority. Generic functions are checked per
   monomorphized instance with the template's requirements copied; a
   monomorphized instance cannot weaken them.
4. **Token operations.** `capability.acquire("c")` is an operation requiring
   capability `c` under rule 2. `capability.use(token, "c")` requires the
   token's static authority to include `c` and that authority must not be
   unknown; the token is the value-level proof of delegation. `attenuate` and
   `revoke` never create authority and are not capability-requiring
   operations themselves; they narrow the carried set. Using a revoked,
   empty, non-token or unknown token is a finding.
5. **FFI and indirect calls.** Every external C ABI call requires `ffi.call`
   under rule 2 at its call site (including calls from generated thunks to
   the C ABI). An unresolved indirect call requires `call.unknown`; a
   resolved closure or function reference is analyzed with that target's
   requirements instead, so known closures are checked transitively and
   unknown call targets stay conservative.
6. **Unannotated standard-library helpers.** Shipped standard-library
   functions are analyzed through the contract table rather than their bodies
   (as in Phase 6); their capability requirement is the catalog entry. A
   standard-library function with no catalog capability is treated as pure
   with respect to authority. External libraries are only reachable through
   FFI and require `ffi.call`, so unmodeled external code cannot silently
   bypass capability checks.
7. **No silent downgrade.** Findings never erase or weaken existing
   provenance, secret or memory-safety findings; the capability dimension is
   additive. Explicit `verify` clauses remain enforceable and independent:
   the capability analysis never disables, rewrites or suppresses a
   `verify`/`reject` clause, and a failed explicit runtime guard still fails
   closed through the existing runtime path.

## 6. Diagnostics, policy and presentation

Two new diagnostic codes are registered:

| Code | Severity / policy | Purpose |
|---|---|---|
| `NRQ4111` | Advisory warning | Confirmed capability finding under the default `advisory` policy. Uses the same `Security warning: NVE protection recommended` baseline, AI-agent directive, limits disclosure and classification as the existing `NRQ4100`-`NRQ4110` advisories. |
| `NRQ3063` | Compile error | The same confirmed finding under `enforce` (`--nve-policy=enforce` or `[nve] policy = "enforce"`). |

Precedence is unchanged: command-line `--nve-policy` overrides the root
manifest `[nve] policy`, which overrides the default `advisory` policy.
`--ignore-warnings` remains presentation-only: it hides warning display but
never changes policy, never suppresses `NRQ3063` and never weakens a
`verify` clause. `NRQ3061` remains the runtime guard failure code;
`NRQ3047` remains reserved for the unrelated `@cfg(capability("..."))`
target catalog; `NRQ3060`, `NRQ3062`, `NRQ4100`-`NRQ4110` and all Phase 6/7/8.1/
8.2 behavior are preserved.

Each diagnostic names the capability and the concrete reason without
revealing runtime values or secrets:

- operation not covered by the module ceiling: names the operation, the
  capability and the module (or says the module declares none);
- function does not declare the required capability: names the function, the
  operation/call and the missing `@requires` name;
- requirement outside the module ceiling: names the function, the declared
  requirement and the module ceiling;
- token use without authority: names the token's trace (parameter, aggregate
  field, capture, returned value), the requested capability and whether the
  token was revoked/empty, unknown or not a capability token;
- FFI / unknown indirect call: names the conservative capability
  (`ffi.call` / `call.unknown`) and the call site.

The advisory text follows the established advisory surface (baseline,
directive, limits disclosure) and includes the capability-specific risk,
recommendation and scope limit; the enforced error text carries the same
finding in error form. Diagnostics are deduplicated per source location,
operation and capability, and each finding is reported once.

## 7. Runtime enforcement and optimization

Compile-time capability checking is not a sandbox. When deployment-time
isolation or a runtime authorization boundary is needed, the program uses
the existing explicit `verify` clauses with the existing `lib/std/nve.nrqba`
`capability("name")` predicate:

```nrqba
import nve;

int function main() {
    verify runtime { assert capability("fs.write"); }
    return 0;
}
```

- `verify runtime { ... }` always emits its guard through the existing
  `nrq_nve_guard` ABI; the runtime evaluates it against the fail-closed
  `NIRQOBA_NVE_CAPABILITIES` allow-list (missing variable or name denies).
  Capability analysis never removes a `runtime` guard and never weakens
  `NIRQOBA_NVE_* ` handling.
- `verify hybrid { ... }` is statically eliminated when the clause is proven.
  For the `capability("name")` predicate the existing static verifier
  preserves its conservative side-effecting treatment (both `runtime` and
  `hybrid` capability guards remain dynamic) unless a future explicitly
  proven rule is added; this milestone does not introduce a new elimination
  path for environment-dependent predicates, so a `hybrid` capability guard
  stays exactly as Phase 7 specified. Static capability proofs instead avoid
  writing the runtime guard at all: a module/function that has satisfied the
  compile-time rules needs no guard and therefore pays zero runtime cost.
- The guard ABI (`nrq_nve_guard` / `nrq_nve_reject_guard`), the verification
  manifest format, the fixed runtime rejection event
  (`NVE runtime violation: code=NRQ3061`, category `capability` for
  capability predicates) and optimizer/LTO behavior are unchanged. The
  capability analysis produces no IR, no global, no metadata and no
  executable code, so optimized and LTO builds preserve the same explicit
  guards and add nothing.
- Ordinary unannotated code retains zero unrequested runtime tax: no guard,
  no metadata, no size change and no run-time overhead beyond the existing
  Phase 6/8.2 compile-time analysis.
- **S4 runtime-mediated TLS:** the explicit runtime authority path also covers
  the TLS client operation `tls.connect`, mapped to the existing `net.connect`
  capability and bound to the exact `host:port` resource. NVE recognizes
  `tls.TlsStream.connect_runtime` as the mediated call and requires the module
  capability ceiling to cover `net.connect` under enforce policy. The runtime
  `nrq_cap_tls_connect` entry validates the same registry/operation/resource/
  lease/revocation state as `net.tcp_connect` before invoking the unchanged
  verified TLS connect implementation. Authority failures return a negative
  code that the standard library maps to `TlsError.AuthorityDenied`; certificate
  and protocol-policy failures are never bypassed or downgraded by an
  authority. Local cryptographic primitives, CSPRNG calls and provider-backed
  key handles are not network authority operations and do not add a runtime
  capability guard to ordinary code.

## 8. Interaction with secrets and memory safety

- **Secrets.** Tokens and secret provenance are independent dimensions. A
  token use does not declassify a secret and does not bypass
  `NRQ4110`/`NRQ3060` disclosure checks; a bearer token value is not
  automatically secret-classified (a program that treats a token as secret
  uses the Phase 8.2 `secret.classify` API). `secret.declassify` requires
  the `secret.declassify` capability, so declassification becomes an
  authority-governed operation in a capability-aware module. Secret
  diagnostics never leak secret contents in capability messages.
- **Memory safety.** The Phase 8.1 memory-safety verifier is untouched;
  capability checks add no memory obligations, no guards and no allocation.
  Secure memory allocation remains under the memory-safety model; capabilities
  do not change its guarantees.
- **Provenance.** Capability findings are independent of and additive to
  provenance data-flow findings; a failed capability check never clears or
  satisfies an untrusted-input sanitizer requirement and vice versa.

## 9. Adversarial qualification plan

Fixtures under `tests/integration/{positive,negative}/nve_capability_*` will
cover at least:

- **Positive**: authorized module/function use of a catalog operation;
  explicit `@requires` delegation chains and cross-module calls; `main`
  exemption with module ceiling; token acquire/use, attenuation downward,
  revocation; tokens through parameters, returns, fields, containers, aliases
  and closures; generic function requirement propagation; explicit
  `verify runtime { assert capability(...); }` allow/deny with the existing
  environment allow-list; an unannotated ordinary program with no capability
  diagnostics, no guard and no metadata (zero-overhead regression).
- **Negative/adversarial**: operation outside module ceiling; missing
  `@requires`; requirement outside ceiling (escalation via declaration);
  transitive missing declaration; call from an unannotated caller to a
  requiring callee; attenuation attempting to add authority (must stay
  narrowed); use of revoked/empty/unknown/non-token value; token smuggled
  through a struct field, list, closure capture or return with insufficient
  authority (false-acceptance probe); unresolved indirect call without
  `call.unknown`; FFI call without `ffi.call`; indirect call through known
  closure with a requiring body; `secret.declassify` without capability;
  advisory vs enforce (`NRQ4111` vs `NRQ3063`), `--ignore-warnings` under
  enforce still failing, manifest-vs-CLI precedence; diagnostics wording and
  no-secret-leak checks; backward compatibility of existing Phase 6/7/8.1/
  8.2 fixtures; optimized and LTO guard-preservation fixtures; static
  elimination/absence of guards for compile-time-only capability programs.

The suite is run on Windows x64 RelWithDebInfo and Release through the
existing `tests/run_tests.py` harness, plus the NVE unit tests, memory-model
tests and targeted `nve_*` fixtures. Benchmarking is performed only if a
material cost change is observed; the expected result for ordinary code is
zero runtime delta and a negligible compile-time-only delta.

## 10. Explicit limitations and non-claims

- The capability model is a compile-time, whole-compilation data-flow and
  declaration check for the modeled standard-library operations and explicit
  annotations. It is not a proof that a program is secure, not an OS sandbox
  and not a runtime taint-tracking system.
- Tokens are compile-time authority evidence with a trivial runtime
  representation; copying a token value copies authority in the model. The
  model does not provide unforgeable runtime tokens, capability memory
  protection, hardware enforcement or protection against a compromised
  process or native code.
- Standard-library functions outside the catalog are assumed pure with
  respect to capabilities by trust in the shipped standard library; custom
  FFI code is covered only as `ffi.call` and is outside the compiler's
  guarantees. Unresolved indirect calls require `call.unknown`; resolved
  closures/function references are analyzed through their summaries.
- Module ceilings and requirements are declaration-level; a module that
  declares `@capability("fs.write")` is allowed to use that authority
  wherever its functions declare it, not only at one call site. There is no
  per-call-site least-privilege narrowing beyond attenuation/token use.
- Runtime enforcement covers only deployment boundaries expressed through
  explicit `verify` clauses and the existing fail-closed environment
  allow-list snapshots; compile-time declarations are not a runtime sandbox.
- The analysis does not model capability lifetimes beyond lexical token
  flow, deploy-time revocation registries or cross-process delegation; there
  is no global mutable permission registry.
- These guarantees do not cover unmodeled operations, libraries, native code,
  hardware, the operating system, side channels or faults outside the stated
  model. No claim of complete attack prevention or universal security is made.

## 11. Platform and validation status

Target: Windows x64 (`x86_64-pc-windows-msvc`) with RelWithDebInfo and Release
builds. Debug is unsupported by design (pinned Release-CRT MLIR SDK). Native
Linux qualification is deferred per `docs/TODO_FOR_LINUX.md`; no Linux claim
is made for this phase. The S4 runtime-mediated TLS addition is likewise
qualified on Windows x64 only; the Linux OpenSSL TLS mirror is unqualified. No
NCA/Altair external implementation is present or required; capability
advisory integration is documented as a compiler-level recommendation surface
only.

## 12. References

- `project_context/NVE_ROADMAP_REVISED.md` section 8.3 (capabilities) and
  section 8.5 (integration and acceptance criteria).
- `project_context/SECURITY_ENGINEERING.md` Phase S4 (capability-based
  authority system) and Phase S5 (secret management).
- `docs/nve/SECRET_HANDLING_DESIGN.md` (Phase 8.2 template and conventions).
- `docs/nve/SEMANTICS.md` sections 11-15 (provenance, runtime enforcement,
  memory safety, policy and secrets).
- `docs/nve/ARCHITECTURE.md`, `docs/nve/THREAT_MODEL.md`,
  `docs/nve/VERIFICATION_MATRIX.md`.
- `compiler/include/nirqoba/NVE/Provenance.h`,
  `compiler/lib/NVE/Provenance.cpp`, `lib/std/nve.nrqba`,
  `lib/std/secret.nrqba`.
