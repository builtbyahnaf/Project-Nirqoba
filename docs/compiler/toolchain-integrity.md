# Toolchain and CI Input Integrity (`1.262-beta`)

This page documents how the Windows developer toolchain and the CI workflows
pin and verify build inputs. It describes input integrity only: matching a
pin proves the bytes are the pinned bytes, not that the upstream toolchain is
trustworthy or that a build using it is safe.

## Pinned inputs (`toolchain/versions.lock.json`)

`toolchain/versions.lock.json` (schema `1`) is the single source of truth for
the pinned LLVM/MLIR SDK archives and minimum tool versions. Nothing in it is
advisory: `scripts/bootstrap.ps1`, `scripts/fetch_llvm_linux.sh` and
`scripts/verify_toolchain.ps1` fail closed when a value does not match.

- `llvm`: Windows x64 LLVM/MLIR `23.1.4` from the portable-mlir-toolchain
  release tag `2026.10.28`, asset
  `llvm-mlir_llvmorg-23.1.4_x86_64-pc-windows-msvc_noassert.tar.zst`, pinned
  by SHA-256 and byte count, installed at `toolchain/llvm-23.1.4` (MSVC ABI,
  dynamic release CRT, no assertions).
- `llvm_linux`: Linux x86_64 LLVM/MLIR `23.1.4` from the same release tag,
  asset
  `llvm-mlir_llvmorg-23.1.4_x86_64-unknown-linux-gnu_noassert.tar.zst`, pinned
  by SHA-256 (`653baa5d...`) and byte count (`289170902`), installed at
  `toolchain/llvm-23.1.4-linux`.
- Minimums for CMake, Ninja, Python, MSVC toolset (`14.40`), `cl` major
  version (`19`) and Windows SDK (`10.0.22000.0`). Unit tests need no external
  test framework.

The Linux pin was computed from a download of the upstream asset; the
upstream release itself is an external artifact and its publisher is not
verified by this repository.

## Windows bootstrap and resolved-toolchain verification

`scripts/bootstrap.ps1` checks Python, CMake, Ninja, zstd, MSVC Build Tools
and the Windows SDK against the lock minimums, downloads the Windows SDK
archive when absent, verifies its byte size and SHA-256 against the lock
before extraction (fail closed), extracts it, and writes the gitignored
`toolchain/toolchain.json` describing the resolved paths and versions.

`toolchain.json` also records `inputDigests`: for `mlir-tblgen`, the MLIR and
LLVM CMake config files, `cl.exe`, and `lld-link` when present, the absolute
path, byte size and SHA-256 of the file on disk at bootstrap time. These
digests are generated locally and detect drift or tampering of the installed
toolchain after bootstrap; they are not a signature and not an external trust
anchor.

`scripts/verify_toolchain.ps1` verifies, before every build and as an explicit
CI step:

- lock and toolchain schema are `1` and the resolved LLVM version equals the
  locked version;
- `llvmPrefix` equals the locked `llvm.install_dir`, and the MLIR/LLVM paths
  and tools from `toolchain.json` live under that prefix;
- required files exist (`vcvars64.bat`, `cl.exe`, Ninja, the MSVC x64 library
  directory, `MLIRConfig.cmake`, `LLVMConfig.cmake`, `mlir-tblgen`, `lld-link`);
- the MSVC toolset, `cl.exe` major version and Windows SDK meet the lock
  minimums;
- every recorded `inputDigests` entry exists, matches its recorded byte size
  and SHA-256, and the required names (`mlir-tblgen`, `MLIRConfig.cmake`,
  `LLVMConfig.cmake`, `cl.exe`) are present without duplicates.

Any mismatch prints `verify-toolchain: ...` naming the input and remediation
and exits `1`. `scripts/build.ps1` runs the verifier after loading
`toolchain.json` and refuses to configure or build on failure (exit `4`).
Re-running `scripts/bootstrap.ps1` after reviewing an intended toolchain
change records fresh digests.

## Linux SDK fetch script

`scripts/fetch_llvm_linux.sh` replaces the raw `curl` download steps in the
CI workflows. It reads `llvm_linux` from `toolchain/versions.lock.json`, is a
no-op when a complete SDK (`MLIRConfig.cmake` and executable `mlir-tblgen`)
is already installed, and otherwise downloads the archive when absent (or
when the cached archive has the wrong byte count), verifies the byte size and
SHA-256 fail closed, extracts the zstd-compressed tar into a temporary
staging directory, validates the SDK layout, and moves the SDK root to the
pinned install directory. `--force` re-extracts. A verification or extraction
failure exits non-zero and leaves no SDK installed; the staging directory is
removed on exit. It requires `python3`, `curl`, `sha256sum`, `zstd` and `tar`.

## CI workflow hardening

`.github/workflows/ci.yml` and `.github/workflows/compiler-quality.yml`:

- declare top-level `permissions: contents: read`;
- set `persist-credentials: false` on every `actions/checkout` step so the
  job token is not left in `.git/config`;
- use `bash scripts/fetch_llvm_linux.sh` for the Linux SDK instead of an
  unverified `curl` download;
- run `scripts/verify_toolchain.ps1` explicitly after `bootstrap.ps1` on
  Windows builds (and `build.ps1` re-checks it);
- keep LLVM/MLIR cache keys tied to the hash of `versions.lock.json`.

## Limits and explicit non-claims

- The recorded input digests cover only the listed files. They do not hash
  every LLVM/MLIR library, header or CMake module in the installed SDK, and a
  restored CI cache is trusted as a cache. The archive SHA-256 is verified at
  download and extraction time; re-verifying the extracted tree beyond the
  recorded inputs is not performed.
- The digests are local observations of the toolchain on the machine that ran
  bootstrap. A different MSVC installation is a different environment:
  bootstrap must be re-run there, and digests from one machine must not be
  copied to another.
- Workflow actions are referenced by major version tags
  (`actions/checkout@v4`, `actions/setup-python@v5`, `actions/cache@v4`,
  `actions/upload-artifact@v4`), not commit SHAs; `apt-get install` packages
  and `py -m pip install ninja` are not version- or hash-pinned by the
  workflows. The pinned LLVM/MLIR archives and local input digests reduce
  drift and tampering of the SDK and resolved toolchain; they do not make CI
  hermetic or reproducible.
- The lock-file SHA-256 checks are integrity checks against the repository
  pins, not signatures from an external trust anchor.
- The Linux fetch script was syntax-checked and exercised fail-closed locally
  under Git Bash on Windows; no Linux CI run is claimed for this change.
