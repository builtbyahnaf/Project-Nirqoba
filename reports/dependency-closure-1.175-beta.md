# Compiler Correctness & Vulkan Dependency Closure Report - `1.175-beta`

**Milestone:** Compiler correctness and Vulkan dependency closure
(`1.175-beta`)
**Branch:** `main`
**Starting commit:** `672ae98d` (`docs(nve): add 1.171-beta completion report`)
**Version:** release label `1.171-beta` -> `1.175-beta` (`NIRQOBA_VERSION_LABEL`
in `CMakeLists.txt` only); numeric project version remains `0.431.0`.
**Validated target:** Windows x64 (`x86_64-pc-windows-msvc`), LLVM/MLIR
`23.1.4`. Native Linux validation is deferred in `TODO_FOR_LINUX.md`; macOS
and non-Windows-x64 targets remain unvalidated.
**Out of scope and not started:** NVE Phase 6 provenance/taint, runtime/hybrid
verification, `assume`, runtime enforcement, proof certificates, Windows
installer work, and unrelated pre-existing CLI/compiler changes.

## 1. Summary

This milestone resolves the reproducible compiler-correctness defects and the
shared Vulkan dynamic-rendering binding gap tracked for the standalone Graphics
consumer:

1. **NVE `NRQ3053` integrity failures** caused by dropping TIR
   `VerifyObligation` markers for unreachable verify clauses after terminators,
   and by double-qualifying generated closure link symbols inside non-root
   modules.
2. **Stale state across repeated receiver calls** caused by classifying
   pointer-loaded accesses as argument-memory accesses, which prevented callee
   `argmem` effects from propagating to `reads_other`/`writes_other`.
3. **Dotted package import gaps**: nested package submodule directories were not
   mapped; unknown three-or-more-segment dotted imports did not report the full
   dotted module as missing; string-literal path imports split dotted filename
   stems.
4. **Shared Vulkan `VK_KHR_dynamic_rendering` / Vulkan 1.3 bindings**:
   exact x64 structures, aliases, constants, flags, resolve modes and layouts,
   plus shared loader dispatch with core-then-`KHR` fallback. Runtime device
   support is not assumed; declaration validation and installed-driver
   dispatch validation are separate fixtures.

No diagnostics, verification guarantees or compiler checks were weakened, and
no runtime check or unverified compatibility claim was added. The standalone
Graphics repository was not modified.

## 2. Root causes, fixes and pre/post evidence

### 2.1 NVE `NRQ3053`: unreachable clauses and non-root-module closures

**Failure 1 - verify clauses after terminators:** static verification records a
vacuous `Proven` obligation for a verify clause in unreachable code, including
statements after `return`, `break` or `continue`. TIR lowering previously
skipped those source statements entirely and emitted no
`VerifyObligation` marker, so the TIR verifier's table/marker pairing reported
`NRQ3053` even though the obligation itself was proven.

**Fix (`compiler/include/nirqoba/TIR/Builder.h`,
`compiler/lib/TIR/Builder.cpp`):** emit metadata-only markers for skipped
verification statements and place them before the block terminator, preserving
the TIR terminator requirement (`NRQ4003`) without introducing runtime
instructions. Covered by `positive/nve_verify_unreachable_clauses` and
`positive/nve_verify_unreachable_clauses_o2` (both expect exit 0, output
`3\n2\n3\n`, and no `NRQ305`, `NRQ4003` or `NRQ5004` errors).

**Failure 2 - non-root-module closures:** closure and function-reference thunk
declarations generated inside a non-root module already carry the module prefix
in their generated symbol name. Lowering qualified them a second time because
the declaration had no link symbol, so TIR verification could not match the
closure's NVE obligation record and reported `NRQ3053`.

**Fix (`compiler/lib/Sema/TypeChecker.cpp`):** record the generated name as the
link symbol on every closure declaration path. Covered by
`positive/nve_verify_closure_nonroot_module` and
`positive/nve_verify_closure_nonroot_module_o2` (capturing, capture-free and
nested closures in a non-root module at default and optimized builds).

**Supporting build fix (`compiler/CMakeLists.txt`):** the `nirqoba` target now
depends on the opt-in runtime archives used during closure linking, and
module-prefixed closure link symbols are preserved through Sema.

**Post-fix qualification:** 91/91 `Nve` unit tests and 143/143 `nve_*`
integration fixtures passed (51 positive, 92 negative; includes both new
unreachable-clause fixtures and the non-root-module closure fixtures).

### 2.2 Repeated receiver calls: stale reads under optimization

**Root cause:** `InferFunctionMemoryEffectsPass`
(`compiler/lib/Lowering/PassPipeline.cpp`) classified accesses through pointers
loaded from argument memory as `AddressOrigin::Argument`. Callee `argmem`
effects on pointers reached through other memory were therefore not propagated
to `reads_other`/`writes_other`, allowing state to be cached or reordered
incorrectly across repeated calls on the same receiver.

**Fix:** model pointer-loaded accesses as `AddressOrigin::Other`, add
`loaded_pointer_origin` to carry the underlying origin, and propagate callee
`argmem` effects to `reads_other`/`writes_other` for non-argument origins.
This fixes the memory-origin modeling defect; it is not a general optimizer or
alias-analysis audit.

**Pre-fix / post-fix observed outputs** (the two printed values are shown as
`first | second`):

| Fixture / configuration | Pre-fix observed | Post-fix observed / expected |
|---|---|---|
| Minimal receiver fixture, `-O2` | `0 \| 20` | `385 \| 70` |
| Minimal receiver fixture, `-O2 --ipo=minimal` | `0 \| 2` | `385 \| 70` |
| Minimal receiver fixture, `-O0` | (already correct) | `385 \| 70` |
| Large-function stress fixture, `-O2` | `901756 \| 2000` | `3503500 \| 7000` |
| Large-function stress fixture, `-O2 --ipo=minimal` | `0 \| 2` | `3503500 \| 7000` |

**Regression fixtures committed:** `receiver_same_call_stale_read_debug`
(`-O0`), `receiver_same_call_stale_read_o2` (`-O2`),
`receiver_same_call_stale_read_ipo_minimal` (`-O2 --ipo=minimal`),
`receiver_same_call_large_stress_o2` (`-O2`) and
`receiver_same_call_large_stress_ipo_minimal` (`-O2 --ipo=minimal`).
Post-fix selection: 5/5 pass.

### 2.3 Dotted package imports and submodule mappings

The implementation was verified against parsing, resolution, visibility,
diagnostics, nested packages and ambiguous imports. Only reproducible gaps were
changed; correct behavior was preserved.

**Fixes:**

- `compiler/lib/Project/ProjectGraph.cpp`: recursively map nested package
  directories to dotted keys, e.g. `lib/pkg/sub/leaf.nrqba` ->
  `pkg.sub.leaf`, with nesting capped at depth 8, deterministic sorting, the
  library entry point skipped, and direct sibling behavior preserved.
- `compiler/lib/Driver/ModuleResolver.cpp`: a dotted import with three or more
  segments and no exact mapping is treated as the full dotted module and
  reports `NRQ3028 module '<full.dotted.path>' not found`. Two-segment dotted
  imports without an exact mapping retain the legacy selective-import meaning;
  exact mappings still promote to whole-module imports.
- `compiler/include/nirqoba/Frontend/Ast.h` and
  `compiler/lib/Sema/TypeChecker.cpp`: `ImportDecl::is_dotted()` is false for
  string-literal path imports, and default-stem derivation splits on `.` only
  for dotted package imports and on `/`/`\` for path imports. Thus
  `import "sub/file.v1";` keeps the default stem `file.v1` and qualified
  access through `file.v1` works.

**Verified preserved behavior:** canonical leaf-name matching
(`dotted_package_leaf_mismatch`), private declaration visibility
(`dotted_package_private_visibility`), unqualified/qualified access forms
(`dotted_package_unqualified_qualified`), legacy two-segment selective imports
(`dotted_package_selective_legacy`), project-own nested library mapping
(`dotted_package_own_library`), nested transitive mapping
(`dotted_package_nested_transitive`), and ambiguous unqualified access
reporting `NRQ3042` with sorted candidates `('pkg.alpha', 'pkg.beta')` and
suggestion `pkg.alpha.value` while qualified access works
(`dotted_package_ambiguous_imports` and
`dotted_package_ambiguous_qualified_ok`).

**New fixtures (11):** `dotted_package_nested_dirs`,
`dotted_package_nested_transitive`, `dotted_package_unqualified_qualified`,
`dotted_package_private_visibility`, `dotted_package_ambiguous_imports`,
`dotted_package_ambiguous_qualified_ok`,
`dotted_package_missing_nested_module`, `dotted_package_leaf_mismatch`,
`dotted_package_selective_legacy`, `dotted_package_own_library`, and
`path_import_dotted_stem`, alongside the existing `dotted_package_imports`
fixture.

**Post-fix import selection:** 50/50 passed for filter
`dotted_package_|path_import_dotted_stem|import_|module_`.

**Remaining limits:** two-segment dotted imports without an exact mapping still
mean legacy `module.item` selective imports; nested mapping is capped at depth
8; ambiguity is diagnosed for unqualified use rather than automatically
resolved.

### 2.4 Shared Vulkan dynamic-rendering bindings

**Declarations (`lib/vulkan/types.nrqba`):**

- Five `@repr(C)` structures matching Khronos `vulkan_core.h` x64 layout:
  `VkRenderingAttachmentInfo` (72 B, align 8),
  `VkRenderingInfo` (72 B, align 8),
  `VkPipelineRenderingCreateInfo` (40 B),
  `VkPhysicalDeviceDynamicRenderingFeatures` (24 B), and
  `VkCommandBufferInheritanceRenderingInfo` (56 B).
- Supporting aliases: `VkFormat`, `VkImageLayout`, `VkAttachmentLoadOp`,
  `VkAttachmentStoreOp`, `VkResolveModeFlagBits`, `VkRenderingFlags`,
  `VkSampleCountFlagBits`.
- Constants: `VK_API_VERSION_1_3 = 4206592`, KHR spec version/extension name,
  sTypes `1000044000`-`1000044004` plus `_KHR` aliases, rendering flags
  (`CONTENTS_SECONDARY_COMMAND_BUFFERS`, `SUSPENDING`, `RESUMING` plus
  `_KHR`), resolve modes (`NONE`, `SAMPLE_ZERO_BIT`, `AVERAGE_BIT`,
  `MIN_BIT`, `MAX_BIT` plus `_KHR`), `VK_ATTACHMENT_STORE_OP_NONE = 1000301000`
  (`_KHR`/`_QCOM`/`_EXT` aliases, distinct from `DONT_CARE`),
  depth/stencil layouts, `VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL = 1000314000`,
  `VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL = 1000314001` plus `_KHR`, and
  `VK_FORMAT_UNDEFINED = 0`.

**Loader (`lib/vulkan/loader.nrqba`):**

- `load_device_proc(dev, core_name, khr_name)` tries
  `vkGetDeviceProcAddr(dev, core_name)` first and falls back to the `KHR`
  alias.
- `PFN_vkCmdBeginRendering`/`PFN_vkCmdEndRendering` plus
  `PFN_vkCmdBeginRenderingKHR`/`PFN_vkCmdEndRenderingKHR` declared.
- `VulkanDevice` has 42 device-level function-pointer fields: 40
  core-required plus the 2 optional dynamic-rendering fields loaded with the
  fallback. The optional fields are excluded from `is_complete()`.
- `has_dynamic_rendering()` reports entry-point availability only.
  `begin_rendering()` and `end_rendering()` are null-safe wrappers.
- The existing `vulkan_swapchain_extent_and_loader` fixture was updated for the
  two optional fields.

**Validation separation:**

- `vulkan_dynamic_rendering_bindings` (compiled and run always): compile-time
  `static_assert` sizes/alignments/constants and runtime byte-offset probes;
  passed, printing `abi_ok`. This validates declarations only.
- `vulkan_dynamic_rendering_runtime` (`requires_vulkan: true`): creates a
  headless device, probes core and `KHR` entry points independently, checks
  wrapper consistency and null-call no-ops; passed against the installed Intel
  Iris Xe Vulkan 1.4 ICD, printing `dynamic_rendering_dispatch_loaded`. It is
  skipped when no ICD is present. No Vulkan SDK/headers or validation layers
  were installed, so validation-layer-clean execution is not claimed.

**Out of scope / still caller-owned:** device extension/feature enablement
(`VkPhysicalDeviceDynamicRenderingFeatures`, `VK_KHR_dynamic_rendering`) and
physical-device feature/API-version queries are not wrapped by a new helper;
callers remain responsible. The swapchain wrapper and render-pass convenience
API are unchanged, and the standalone Graphics render-pass implementation was
not migrated in this repository.

## 3. Qualification and test results

All validation below ran on Windows x64 with a fresh `RelWithDebInfo` rebuild
from the final `1.175-beta` source. Filtered integration selections were run
with `--skip-memory-model`; no full repository test-suite rerun is claimed.

| Check | Command / selection | Result |
|---|---|---|
| Fresh rebuild | `scripts/build.ps1 -Configuration RelWithDebInfo -Target nirqoba -Clean`, then `-Target nirqoba_unit_tests` | Build succeeded; `--version` reports `Nirqoba version 1.175-beta`, LLVM/MLIR `23.1.4`, target `x86_64-pc-windows-msvc` |
| NVE unit tests | `nirqoba_unit_tests.exe Nve` | 91/91 passed |
| NVE integration | `tests/run_tests.py --filter "nve_"` | 143/143 passed (51 positive, 92 negative) |
| NVE manifest/IR coverage | Included above (`NveTirIntegrity.*`, `NveVerificationIR.*`, unreachable-clause and closure fixtures) | Passed |
| Stale receiver reads | `--filter "receiver_same_call_"` | 5/5 passed (`-O0`, `-O2`, `-O2 --ipo=minimal`, both large-function stress fixtures) |
| Imports / dotted packages | `--filter "dotted_package_|path_import_dotted_stem|import_|module_"` | 50/50 passed |
| Vulkan bindings and runtime | `--filter "vulkan_"` | 27/27 passed (includes ABI fixture and installed-driver dynamic-rendering runtime fixture) |
| Graphics consumer integration | `nirqoba test --no-warnings` in `build/tmp-graphics-check` (temporary copy; Graphics repository untouched) | Exit 0, 47/47 tests `... ok`, elapsed ~884.6 s; output in `build/tmp-graphics-check/graphics-test-output.txt` |

**Environment details:** installed Vulkan ICD was an Intel Iris Xe Vulkan 1.4
driver; no Vulkan SDK/headers or validation layers were installed. The runtime
dynamic-rendering fixture is skipped when no ICD is present. For the Graphics
integration run, the temporary copy recreated the `lib/vulkan`, `lib/win32`
and `lib/std` junctions to this repository's shared libraries, excluding
`.git` and `scratch/`; the real Graphics checkout's pre-existing dirty
`README.md` and `scratch/` were preserved.

## 4. Commit and scope integrity

- Milestone history: `git log --oneline 672ae98d..HEAD` contains 42 commits
  including this report commit: 41 milestone commits plus the unrelated
  preserved user commit `f53e5251` (`docs: uploaded nnc roadmap`), which
  adds `project_context/NNC_ROADMAP.md` and was not changed.
- Changes were made as atomic conventional commits for implementation, tests,
  version label, documentation and this report. No AI attribution or
  `Co-authored-by` trailers were added.
- No push, publish, tag or release was performed.
- Unrelated working-tree changes were preserved and not included in milestone
  commits: `compiler/lib/CLI/Driver.cpp`, `docs/compiler/cli.md`,
  `tests/unit/cli_test.cpp`, and the pre-existing Altair/dep-info hunks and
  Graphics-related additions in `docs/TODO.md`.
- The standalone Graphics repository was not modified; its tests ran only in a
  temporary copy using the updated shared libraries.

## 5. Remaining limitations, unresolved work and deferrals

- **Platform validation:** Windows x64 is the only validated target. Native
  Linux validation for `1.175-beta` is deferred in `TODO_FOR_LINUX.md`;
  macOS and other architectures remain unvalidated.
- **Vulkan runtime coverage:** runtime validation requires an installed ICD and
  is skipped otherwise; no Vulkan SDK/headers or validation layers were
  installed, so validation-layer-clean execution is not claimed. The runtime
  fixture validates dispatch wiring, not rendered output or device feature
  support. A dedicated dynamic-rendering feature/core-version query helper is
  not provided, and the swapchain wrapper remains unchanged.
- **Graphics migration:** the shared bindings are available, but the standalone
  Graphics render-pass implementation was not changed or migrated here. Its
  integration run passed 47/47 tests on Windows in a temporary copy; Linux
  parity must be rerun natively.
- **Dotted imports:** two-segment dotted imports without an exact mapping retain
  legacy selective-import meaning; nested mapping depth is capped at 8;
  unqualified ambiguity is diagnosed, not auto-resolved.
- **Stale-read fix scope:** this corrects pointer-loaded memory-origin/effect
  propagation for the reported repeated receiver-call pattern. It is not a
  general optimizer, aliasing or concurrency audit.
- **NVE scope:** Phase 6 provenance/taint was not started; no new NVE
  performance benchmark was produced for `1.175-beta`. Existing `1.171-beta`
  benchmark numbers remain historical.
- **Unrelated work:** Windows installer work, full-repository test sweeps, and
  the pre-existing unrelated CLI/compiler changes remain outside this milestone.
