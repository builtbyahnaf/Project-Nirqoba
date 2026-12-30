#!/usr/bin/env bash
# Fetches, verifies and extracts the pinned Linux LLVM/MLIR SDK used by CI.
#
# Reads the llvm_linux pin from toolchain/versions.lock.json, downloads the
# archive when it is absent, verifies its byte size and SHA-256 fail-closed,
# extracts it, and installs the SDK at the pinned install_dir. Re-running with
# a complete SDK is a no-op; pass --force to re-extract.
#
# The SHA-256 is an integrity check against the upstream asset pinned in the
# repository. It does not establish who built the upstream toolchain.
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
lock_path="$repo_root/toolchain/versions.lock.json"

fail() {
    echo "fetch-llvm-linux: $*" >&2
    exit 1
}

force=0
if [ "${1:-}" = "--force" ]; then
    force=1
fi

[ -f "$lock_path" ] || fail "missing $lock_path"
command -v python3 >/dev/null 2>&1 || fail "python3 is required to read $lock_path"
command -v curl >/dev/null 2>&1 || fail "curl is required to download the Linux SDK"
command -v sha256sum >/dev/null 2>&1 || fail "sha256sum is required to verify the Linux SDK"

eval "$(python3 - "$lock_path" <<'PY'
import json, shlex, sys

with open(sys.argv[1], encoding="utf-8") as handle:
    lock = json.load(handle)
pin = lock["llvm_linux"]
for key in ("version", "asset", "url", "sha256", "install_dir"):
    print("PIN_%s=%s" % (key.upper(), shlex.quote(str(pin[key]))))
print("PIN_BYTES=%s" % shlex.quote(str(int(pin["bytes"]))))
PY
)"

[ -n "${PIN_SHA256:-}" ] || fail "llvm_linux pin has no sha256 in $lock_path"

sdk_dir="$repo_root/$PIN_INSTALL_DIR"

if [ "$force" -eq 0 ] && [ -f "$sdk_dir/lib/cmake/mlir/MLIRConfig.cmake" ] && [ -x "$sdk_dir/bin/mlir-tblgen" ]; then
    echo "fetch-llvm-linux: LLVM/MLIR $PIN_VERSION already present at $sdk_dir"
    exit 0
fi

downloads="$repo_root/toolchain/downloads"
mkdir -p "$downloads"
archive="$downloads/$PIN_ASSET"

need_download=1
if [ -f "$archive" ] && [ "$(wc -c < "$archive")" -eq "$PIN_BYTES" ]; then
    need_download=0
fi
if [ "$need_download" -eq 1 ]; then
    echo "fetch-llvm-linux: downloading $PIN_ASSET"
    rm -f "$archive.part"
    curl -L --fail --retry 3 -o "$archive.part" "$PIN_URL"
    mv "$archive.part" "$archive"
fi

actual_bytes="$(wc -c < "$archive")"
[ "$actual_bytes" -eq "$PIN_BYTES" ] || fail "archive is $actual_bytes bytes, but the lock pins $PIN_BYTES bytes"
actual_sha="$(sha256sum "$archive" | awk '{print $1}')"
if [ "$actual_sha" != "$PIN_SHA256" ]; then
    fail "SHA-256 mismatch for $PIN_ASSET: got $actual_sha, expected $PIN_SHA256. Delete $archive and retry."
fi
echo "fetch-llvm-linux: verified sha256 $actual_sha ($actual_bytes bytes)"

if [ "$need_download" -eq 0 ] && [ -f "$archive.part" ]; then
    rm -f "$archive.part"
fi

command -v zstd >/dev/null 2>&1 || fail "zstd is required to extract $PIN_ASSET"
command -v tar >/dev/null 2>&1 || fail "tar is required to extract $PIN_ASSET"

staging="$(mktemp -d "$downloads/staging.XXXXXX")"
trap 'rm -rf "$staging"' EXIT

if ! zstd -d -c "$archive" | tar -xf - -C "$staging"; then
    fail "failed to decompress or extract $PIN_ASSET"
fi

config="$(find "$staging" -type f -name MLIRConfig.cmake | head -n 1 || true)"
[ -n "$config" ] || fail "MLIRConfig.cmake not found in $PIN_ASSET"
sdk_root="$(dirname "$(dirname "$(dirname "$(dirname "$config")")")")"
[ -d "$sdk_root/bin" ] && [ -d "$sdk_root/lib" ] || fail "unexpected SDK layout in $PIN_ASSET"

mkdir -p "$(dirname "$sdk_dir")"
if [ -e "$sdk_dir" ]; then
    rm -rf "$sdk_dir"
fi
if [ "$sdk_root" = "$staging" ]; then
    mv "$staging" "$sdk_dir"
    trap - EXIT
else
    mv "$sdk_root" "$sdk_dir"
fi

[ -f "$sdk_dir/lib/cmake/mlir/MLIRConfig.cmake" ] || fail "extracted SDK is missing MLIRConfig.cmake"
[ -x "$sdk_dir/bin/mlir-tblgen" ] || fail "extracted SDK is missing mlir-tblgen"
echo "fetch-llvm-linux: extracted LLVM/MLIR $PIN_VERSION to $sdk_dir"
