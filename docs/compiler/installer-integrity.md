# Installer and Distribution Integrity (`1.262-beta`)

This page documents the payload integrity and version-policy (anti-rollback)
checks in the Windows and Linux installers. Both are integrity and local
policy checks; neither makes the installer binary authentic or prevents every
downgrade.

The installers are developed in separate repositories (`windows_installer/`
and `linux_installer/`), ignored by the parent repository. Changes described
here are committed in those repositories at release `1.262-beta`; the parent
repository tracks the Windows helper unit tests in
`tests/unit/installer_safety_test.cpp`.

## Windows installer

### Payload digest pin

`build_scripts/generate_payload_header.ps1` reads the packed NRQB payload,
computes its SHA-256 and byte length, and generates
`installer_payload_generated.h` with `NIRQOBA_PAYLOAD_SHA256` and
`NIRQOBA_PAYLOAD_SIZE`. The payload must start with the expected payload
magic; the script rejects a non-NRQB input. At runtime `LoadPayloadBuffer`
verifies both the embedded payload and an explicit `--payload` override
against the compiled-in size and SHA-256 before any extraction; a mismatch or
truncation fails closed.

This pin is an integrity check, not code signing: anyone who can rebuild or
replace the installer can regenerate the pin. The installer executable is not
code signed, so authenticity still depends on how it is distributed.

### Version policy (anti-rollback)

`src/installer_safety.h` provides release-label parsing, comparison and the
install-version policy. The installed version is read from the uninstall
registry key's `DisplayVersion` value for the selected installation scope
and compared with the installer's own release label:

- Labels are `N.N[.N[.N]][-prerelease]`: 2 to 4 numeric components each up to
  2147483647, with an optional 1..32 character ASCII alphanumeric/dot
  prerelease (no empty dot-separated segments).
- Numeric components compare first (shorter vectors padded with zero), then a
  release outranks a prerelease with the same numbers, then prereleases
  compare lexicographically.
- Missing installed value: fresh install. Equal label: reinstall. Newer label:
  upgrade. Older label or malformed installed/candidate label: refused before
  extraction with an explanatory error.
- The policy is evaluated per installation scope, and an administrator can
  bypass it. Uninstalling and then installing an older release is allowed.

Limits: a user who can write the registry can delete or alter the recorded
version; the check is not protected from an attacker with administrative
control; and there is no cross-process lock between the version check and the
payload extraction/installation, so concurrent installers can race.

Qualification in `1.262-beta`: PowerShell parsing of the build scripts and
the generated-header script behaviour were checked with a temporary payload
(expected size/SHA-256 and non-NRQB rejection); `installer_main.cpp` was
compile-checked with MSVC using generated headers; the helper logic is covered
by `InstallerSafetyTest` (9/9 passing on Windows x64 `RelWithDebInfo`). A full
installer executable rebuild and end-to-end installer UI run were not part of
S6 qualification.

## Linux installer

### Payload digest footer (`NRQBPKG2`)

The payload appended to the Linux installer ELF ends with a 56-byte
`NRQBPKG2` footer: magic `NRQBPKG2`, uint64 little-endian payload offset,
uint64 little-endian payload length, and a 32-byte SHA-256 digest of the
payload bytes. `append_payload.py` writes this footer. `PayloadReader` maps
the ELF, validates the footer bounds and the payload range, and recomputes
SHA-256 before exposing the payload; a mismatch, truncation, malformed footer
or legacy `NRQBPKG1` (32-byte FNV-1a) footer fails closed. `--check-payload`
prints the verified digest as `sha256 <hex>`.

The footer is an integrity check built from a self-contained SHA-256
implementation in the Linux installer sources. It is not code signing:
replacing the installer ELF replaces its footer digest too, and the ELF is
not code signed.

### Version policy (anti-rollback)

`installer_engine.hpp/.cpp` record the installed release label in
`<install_root>/.nirqoba-installed-version`. The record is bounded to 80
bytes; symlinks, non-regular files, oversized, empty and malformed records
fail closed. Labels and ordering follow the same rules as the Windows
installer. The policy is checked before any extraction and again immediately
before the staged tree is committed. The metadata file is written into the
staging tree and committed atomically with it, so a cancelled or failed
install leaves the existing installation and version record untouched. The
uninstaller removes the installation root including the record.

Limits: the footer is integrity, not authenticity; anti-rollback is a local
policy check against the record inside the chosen install root, so a user who
can write that root can delete or edit the record, and a separate installation
root (for example per-user alongside system-wide) has its own record. There is
no cross-process lock around the final commit rename, so two concurrent
installers can still race between the pre-commit re-check and the rename. An
install is allowed after an uninstall.

Qualification in `1.262-beta`: the Linux installer Python tooling test suite
passed 13/13; the C++ `Sha256`
implementation was compiled on Windows with MSVC via POSIX shims and matched
Python `hashlib` on 15 vectors; the version-policy section extracted from
`installer_engine.cpp` was compiled and run with MinGW g++ on Windows and all
policy checks passed. The full Linux installer engine self-test and UI could
not be executed on the Windows qualification host (no Linux runtime or WSL was
available) and no Linux installer binary was built or run in S6. Linux
installer runtime behaviour therefore remains unqualified pending a Linux run.

## Relationship to compiler supply-chain evidence

Installer payload digests and version records protect the installation path.
They are independent of compiler provenance, signatures and
`NIRQOBA-ROLLBACK-V1` state, which are checked by `nirqoba verify` and the
build command. Neither mechanism implies the other.
