#!/usr/bin/env python3
"""
Nirqoba Phase 1 Integration Test Runner.
Uses only the Python standard library.
"""

import argparse
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from contextlib import contextmanager
from pathlib import Path


REPO_ROOT = Path(__file__).resolve().parent.parent

# Every top-level key a fixture may declare. Unknown keys are rejected so a
# typo such as `expect_stdout_contain` fails the case instead of being ignored.
ALLOWED_EXPECT_KEYS = {
    "mode", "platforms", "expect_exit", "expect_program_exit", "expect_stdout",
    "expect_stdout_contains", "expect_stdout_not_contains", "expect_stderr_contains",
    "expect_stderr_not_contains", "expect_stderr", "expect_stderr_counts",
    "expect_error_code", "expect_stdout_index_order",
    "expect_ir_contains", "expect_ir_not_contains", "expect_ir_counts",
    "expect_optimized_ir_contains", "expect_optimized_ir_not_contains",
    "expect_optimized_ir_counts", "expect_asm_contains", "expect_asm_not_contains",
    "expect_files", "expect_no_files", "args", "stdin", "cwd", "flags",
    "servers", "timeout", "env", "expect_stdout_contains_by_platform",
    "expect_stdout_not_contains_by_platform", "expect_ir_contains_by_platform",
    "expect_ir_not_contains_by_platform", "expect_optimized_ir_contains_by_platform",
    "expect_optimized_ir_not_contains_by_platform", "expect_asm_contains_by_platform",
    "expect_asm_not_contains_by_platform", "build_args", "run_args", "command",
    "module_paths", "profile_file", "check_coff_header", "requires_vulkan",
    "requires_console", "pre_run", "source_file", "project",
}


def remove_tree(path, attempts=10, delay=0.3):
    """Best-effort recursive removal that tolerates Windows handle races.

    A child process that a fixture spawned may keep a directory busy for a
    moment after the test finishes. Retry a few times and never raise from
    cleanup: the case result is already known and a leftover temp directory is
    preferable to losing the summary.
    """
    path = Path(path)
    for attempt in range(attempts):
        shutil.rmtree(path, ignore_errors=True)
        if not path.exists():
            return True
        if attempt + 1 < attempts:
            time.sleep(delay)
    return not path.exists()


# Per-case wall-clock limit. Set by `case_timeout` around each case so every
# command, server wait, and PGO stage in that case shares one deadline instead
# of each subprocess being allowed to hang forever.
_CASE_TIMEOUT = None
_CASE_DEADLINE = None


class CaseTimeoutError(RuntimeError):
    """Raised when a case exceeds its configured per-case time limit."""


@contextmanager
def case_timeout(seconds):
    global _CASE_TIMEOUT, _CASE_DEADLINE
    previous = (_CASE_TIMEOUT, _CASE_DEADLINE)
    _CASE_TIMEOUT = seconds if seconds and seconds > 0 else None
    _CASE_DEADLINE = (
        time.monotonic() + _CASE_TIMEOUT if _CASE_TIMEOUT is not None else None
    )
    try:
        yield
    finally:
        _CASE_TIMEOUT, _CASE_DEADLINE = previous


def _kill_process_tree(proc):
    """Kills a timed-out child and, on POSIX, anything it spawned."""
    if sys.platform == "win32":
        # Always ask taskkill for the whole tree: the leader may already have
        # exited while a descendant still holds inherited pipes open.
        try:
            subprocess.run(
                ["taskkill", "/F", "/T", "/PID", str(proc.pid)],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                timeout=5,
            )
        except Exception:
            pass
        try:
            proc.kill()
        except OSError:
            pass
        return
    # On POSIX the child is started in its own session/process group. The
    # group can outlive a leader that already exited, so always signal it and
    # ignore ProcessLookupError when nothing is left.
    try:
        os.killpg(proc.pid, signal.SIGKILL)
    except (ProcessLookupError, PermissionError, OSError):
        try:
            proc.kill()
        except OSError:
            pass


def run_command(cmd, cwd=None, stdin_text=None, env_overrides=None):
    # A fixture that reads stdin declares it as `stdin` in its spec; the text is
    # handed to the compiler process, which the program it runs inherits.
    # Optional `env` overrides let environment fixtures inject deterministic
    # variables without mutating the runner's own environment.
    if cwd is None:
        # Commands without an explicit working directory run from the
        # repository root rather than inheriting wherever the caller happened
        # to start the runner.
        cwd = str(REPO_ROOT)
    env = None
    if env_overrides:
        env = os.environ.copy()
        for key, value in env_overrides.items():
            if value is None:
                env.pop(key, None)
            else:
                env[key] = str(value)

    timeout = None
    if _CASE_DEADLINE is not None:
        timeout = _CASE_DEADLINE - time.monotonic()
        if timeout <= 0:
            raise CaseTimeoutError(
                f"case exceeded its {_CASE_TIMEOUT:g}s per-case timeout before "
                f"running: {' '.join(str(part) for part in cmd)}"
            )

    popen_kwargs = {}
    if sys.platform != "win32":
        # Put each command in its own process group so a timeout kills the
        # compiler's child program too instead of leaving it running.
        popen_kwargs["start_new_session"] = True
    # Capture bytes and decode explicitly. Letting subprocess decode in its
    # reader thread loses an invalid-UTF-8 error (the thread dies and
    # communicate returns no text), so strict decoding happens here where the
    # failure is deterministic and can name the command.
    proc = subprocess.Popen(
        [str(part) for part in cmd],
        cwd=cwd,
        stdin=subprocess.PIPE if stdin_text is not None else None,
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        **popen_kwargs,
    )
    stdin_bytes = stdin_text.encode("utf-8") if stdin_text is not None else None
    try:
        out_raw, err_raw = proc.communicate(input=stdin_bytes, timeout=timeout)
    except subprocess.TimeoutExpired as exc:
        _kill_process_tree(proc)
        def partial(value):
            if isinstance(value, bytes):
                return value.decode("utf-8", errors="replace")
            return value or ""
        try:
            final_out, final_err = proc.communicate(timeout=5)
            out = partial(final_out)
            err = partial(final_err)
        except (subprocess.TimeoutExpired, ValueError, OSError):
            out = partial(exc.stdout)
            err = partial(exc.stderr)
        out = out.replace("\r\n", "\n")
        err = err.replace("\r\n", "\n")
        detail = ""
        if out.strip():
            detail += f"\nPartial stdout:\n{out[-1000:]}"
        if err.strip():
            detail += f"\nPartial stderr:\n{err[-1000:]}"
        raise CaseTimeoutError(
            f"command timed out after {_CASE_TIMEOUT:g}s (per-case limit): "
            f"{' '.join(str(part) for part in cmd)}{detail}"
        ) from None
    out = (out_raw or b"").decode("utf-8", errors="strict")
    err = (err_raw or b"").decode("utf-8", errors="strict")
    # Normalize line endings once for every comparison and diagnostic so the
    # Windows and POSIX output streams are judged identically.
    return proc.returncode, out.replace("\r\n", "\n"), err.replace("\r\n", "\n")


def vulkan_driver_available():
    """True when this machine can create a Vulkan instance with a device.

    The loader alone is not enough: it also needs at least one installed
    driver. CI runners ship the loader but no GPU, so the Vulkan fixture skips
    there instead of reporting the missing driver as a language failure. The
    probe asks the loader for an instance and counts the physical devices,
    which is exactly what the fixture needs before it can continue.
    """
    if sys.platform != "win32":
        return False
    import ctypes

    VK_STRUCTURE_TYPE_APPLICATION_INFO = 0
    VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO = 1
    VK_SUCCESS = 0

    class VkApplicationInfo(ctypes.Structure):
        _fields_ = [
            ("sType", ctypes.c_int),
            ("pNext", ctypes.c_void_p),
            ("pApplicationName", ctypes.c_char_p),
            ("applicationVersion", ctypes.c_uint32),
            ("pEngineName", ctypes.c_char_p),
            ("engineVersion", ctypes.c_uint32),
            ("apiVersion", ctypes.c_uint32),
        ]

    class VkInstanceCreateInfo(ctypes.Structure):
        _fields_ = [
            ("sType", ctypes.c_int),
            ("pNext", ctypes.c_void_p),
            ("flags", ctypes.c_uint32),
            ("pApplicationInfo", ctypes.POINTER(VkApplicationInfo)),
            ("enabledLayerCount", ctypes.c_uint32),
            ("ppEnabledLayerNames", ctypes.c_void_p),
            ("enabledExtensionCount", ctypes.c_uint32),
            ("ppEnabledExtensionNames", ctypes.c_void_p),
        ]

    try:
        loader = ctypes.WinDLL("vulkan-1.dll")
    except OSError:
        return False
    create_instance = loader.vkCreateInstance
    create_instance.argtypes = [ctypes.POINTER(VkInstanceCreateInfo),
                                ctypes.c_void_p,
                                ctypes.POINTER(ctypes.c_void_p)]
    create_instance.restype = ctypes.c_int
    destroy_instance = loader.vkDestroyInstance
    destroy_instance.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
    destroy_instance.restype = None

    application = VkApplicationInfo(
        VK_STRUCTURE_TYPE_APPLICATION_INFO, None, b"nirqoba-test-probe", 1,
        b"nirqoba", 1, 0)
    create_info = VkInstanceCreateInfo(
        VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, None, 0,
        ctypes.pointer(application), 0, None, 0, None)
    instance = ctypes.c_void_p()
    if create_instance(ctypes.byref(create_info), None,
                       ctypes.byref(instance)) != VK_SUCCESS:
        return False
    try:
        get_proc = loader.vkGetInstanceProcAddr
        get_proc.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        get_proc.restype = ctypes.c_void_p
        address = get_proc(instance, b"vkEnumeratePhysicalDevices")
        if not address:
            return False
        enumerate_devices = ctypes.CFUNCTYPE(
            ctypes.c_int, ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint32),
            ctypes.c_void_p)(address)
        count = ctypes.c_uint32(0)
        if enumerate_devices(instance, ctypes.byref(count), None) != VK_SUCCESS:
            return False
        return count.value > 0
    finally:
        destroy_instance(instance, None)


_CONSOLE_PROBE_RESULT = None


def win32_console_available():
    """True when a child process can allocate a private Win32 console.

    Fixtures that exercise real Win32 console APIs detach from the inherited
    console and call `AllocConsole` before opening `CONIN$`/`CONOUT$`. Some
    service-session or minimal Windows hosts cannot allocate a private console
    even though the API is available. Probe in a throwaway child process so the
    runner's own stdio and console are never disturbed; the result is cached
    for the run.
    """
    global _CONSOLE_PROBE_RESULT
    if _CONSOLE_PROBE_RESULT is not None:
        return _CONSOLE_PROBE_RESULT
    if sys.platform != "win32":
        _CONSOLE_PROBE_RESULT = False
        return False
    probe = (
        "import ctypes\n"
        "k = ctypes.WinDLL('kernel32', use_last_error=True)\n"
        "k.FreeConsole()\n"
        "if not k.AllocConsole():\n"
        "    raise SystemExit(1)\n"
        "k.CreateFileW.argtypes = [ctypes.c_wchar_p, ctypes.c_uint32,"
        " ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32,"
        " ctypes.c_void_p]\n"
        "k.CreateFileW.restype = ctypes.c_void_p\n"
        "h = k.CreateFileW('CONIN$', 0xC0000000, 3, None, 3, 0, None)\n"
        "ok = h not in (None, ctypes.c_void_p(-1).value)\n"
        "if ok:\n"
        "    k.CloseHandle.argtypes = [ctypes.c_void_p]\n"
        "    k.CloseHandle(h)\n"
        "k.FreeConsole()\n"
        "raise SystemExit(0 if ok else 1)\n"
    )
    try:
        result = subprocess.run(
            [sys.executable, "-c", probe],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            timeout=20,
        )
        _CONSOLE_PROBE_RESULT = result.returncode == 0
    except Exception:
        _CONSOLE_PROBE_RESULT = False
    return _CONSOLE_PROBE_RESULT


def platform_exe_suffix():
    return ".exe" if sys.platform == "win32" else ""


def platform_obj_suffix():
    return ".obj" if sys.platform == "win32" else ".o"


def map_platform_artifact_name(name):
    if sys.platform == "win32":
        return name
    if name.endswith(".exe"):
        return name[:-4]
    if name.endswith(".obj"):
        return name[:-4] + ".o"
    return name


def find_llvm_profdata(compiler_exe):
    """Locates llvm-profdata next to the compiler or in the packaged toolchain."""
    exe_name = "llvm-profdata" + platform_exe_suffix()
    candidates = [
        compiler_exe.parent / exe_name,
        compiler_exe.resolve().parents[3] / "toolchain" / "llvm-23.1.4" / "bin" / exe_name,
    ]
    on_path = shutil.which("llvm-profdata")
    if on_path:
        candidates.append(Path(on_path))
    for candidate in candidates:
        if candidate.exists():
            return candidate
    return None


def find_llvm_objdump(compiler_exe):
    """Locates llvm-objdump next to the compiler or in the packaged toolchain."""
    exe_name = "llvm-objdump" + platform_exe_suffix()
    candidates = [
        compiler_exe.parent / exe_name,
        compiler_exe.resolve().parents[3] / "toolchain" / "llvm-23.1.4" / "bin" / exe_name,
    ]
    on_path = shutil.which("llvm-objdump")
    if on_path:
        candidates.append(Path(on_path))
    for candidate in candidates:
        if candidate.exists():
            return candidate
    # The pruned Linux LLVM SDK may omit llvm-objdump. GNU objdump accepts the
    # same `-d --no-show-raw-insn` flags and produces the ELF header line and
    # register mnemonics the assembly fixtures assert on.
    if sys.platform != "win32":
        fallback = shutil.which("objdump")
        if fallback:
            return Path(fallback)
    return None


def compiler_runtime_version(compiler_exe):
    """Returns the version string the runtime reports for this build.

    Expectations may write `{version}` instead of pinning a literal. The runtime
    appends its configuration to the compiler's label (`0.286-beta` becomes
    `0.286-beta-phase6`), so a release bump cannot leave a stale expectation
    behind the way memory_advanced was left asserting `0.266-beta-phase6`.
    """
    code, out, _ = run_command([str(compiler_exe), "--version"])
    if code != 0:
        return None
    match = re.search(r"Nirqoba version\s+(\S+)", out)
    if not match:
        return None
    label = match.group(1)
    phase_match = re.search(r"\(Phase\s*(\d+)\)", out)
    if phase_match:
        return f"{label}-phase{phase_match.group(1)}"
    # Recent `--version` output no longer prints the phase. Read it from the
    # generated header next to the build output instead, so `{version}` keeps
    # tracking the runtime's `<label>-phase<N>` string.
    header = compiler_exe.resolve().parents[1] / "include" / "nirqoba" / "Version.h"
    if header.exists():
        header_match = re.search(
            r'#define\s+NIRQOBA_PHASE\s+"(\d+)"',
            header.read_text(encoding="utf-8", errors="replace"),
        )
        if header_match:
            return f"{label}-phase{header_match.group(1)}"
    return label


def expand_version_tokens(value, version):
    """Replaces `{version}` in every string of an expectation value."""
    if version is None:
        return value
    if isinstance(value, str):
        return value.replace("{version}", version)
    if isinstance(value, list):
        return [expand_version_tokens(item, version) for item in value]
    if isinstance(value, dict):
        return {key: expand_version_tokens(item, version) for key, item in value.items()}
    return value


def check_coff_header(obj_path):
    """Verifies that obj_path starts with the AMD64 COFF machine header (0x8664 in little-endian: 0x64 0x86)."""
    with open(obj_path, "rb") as f:
        header = f.read(2)
        if len(header) < 2:
            return False, "File is too short to be a COFF object"
        if header[0] == 0x64 and header[1] == 0x86:
            return True, "Valid AMD64 COFF machine header (0x8664)"
        return False, f"Expected 0x64 0x86, got {header.hex()}"


def as_needle_list(value):
    """Normalizes a string or list expectation into a list of substrings.

    Some specs spell a single expectation as a string and others as a list.
    Iterating a bare string would silently test each character instead of the
    whole diagnostic, so both spellings are accepted explicitly.
    """
    if value is None:
        return []
    if isinstance(value, str):
        return [value]
    return list(value)


def platform_entries(spec, key):
    """Returns a list expectation plus any entry targeted at this platform."""
    entries = as_needle_list(spec.get(key))
    by_platform = spec.get(key + "_by_platform")
    if isinstance(by_platform, dict):
        entries.extend(as_needle_list(by_platform.get(sys.platform)))
    return entries


def check_outputs(spec, out, err, stage):
    """Applies the stdout/stderr assertions shared by the normal and PGO modes."""
    out, err = out.replace("\r\n", "\n"), err.replace("\r\n", "\n")
    if spec.get("expect_error_code") and spec["expect_error_code"] not in err:
        return False, f"{stage}: stderr does not contain error code {spec['expect_error_code']!r}.\nGot:\n{err}"
    if spec.get("expect_stdout") is not None:
        normalized_out = out.replace("\r\n", "\n")
        normalized_exp = spec["expect_stdout"].replace("\r\n", "\n")
        if normalized_out != normalized_exp:
            return False, (
                f"{stage}: stdout mismatch.\nExpected:\n{normalized_exp}\nGot:\n{normalized_out}"
            )

    for needle in platform_entries(spec, "expect_stdout_contains"):
        if needle not in out:
            return False, f"{stage}: stdout does not contain '{needle}'.\nGot:\n{out}"

    for needle in platform_entries(spec, "expect_stdout_not_contains"):
        if needle in out:
            return False, f"{stage}: stdout unexpectedly contains '{needle}'.\nGot:\n{out}"

    if spec.get("expect_stderr_contains") is not None:
        for needle in as_needle_list(spec["expect_stderr_contains"]):
            if needle not in err:
                return False, f"{stage}: stderr does not contain '{needle}'.\nGot:\n{err}"

    # A report is only meaningful if it says a thing *and* does not say another:
    # the negative side of a classifier needs the absence to be asserted too.
    for needle in as_needle_list(spec.get("expect_stderr_not_contains", [])):
        if needle in err:
            return False, f"{stage}: stderr unexpectedly contains '{needle}'.\nGot:\n{err}"

    return True, "PASSED"


def run_pgo_roundtrip(case_dir, source_file, compiler_exe, temp_dir, spec):
    """Builds instrumented code, runs it, merges the profile, and rebuilds.

    The round trip is what proves reproducibility and consumption: the profile
    is produced by executing the program, not checked in, and every stage uses
    the compiler's public command line.
    """
    extra_args = spec.get("args", [])
    pgo_dir = temp_dir / f"pgo_{case_dir.name}"
    pgo_dir.mkdir(parents=True, exist_ok=True)

    # 1. Instrumented build. The executable links the profile runtime.
    code, out, err = run_command(
        [str(compiler_exe), "build", str(source_file),
         "--out-dir", str(pgo_dir), "--pgo-generate"] + extra_args
    )
    if code != 0:
        # --pgo-generate links LLVM's profile runtime. Linux builds normally
        # produce it from the vendored compiler-rt (nirqoba_pgo_profile_runtime)
        # as <build>/lib/libclang_rt.profile-<arch>.a; the pinned Windows LLVM
        # SDK does not ship compiler-rt. A toolchain without a matching runtime
        # cannot run this case at all, so it is skipped with the reason instead
        # of reported as a compiler failure; every other failure of the same
        # build still fails.
        if "clang_rt.profile" in err:
            if sys.platform == "win32":
                detail = (
                    "clang_rt.profile-x86_64.lib; install compiler-rt into "
                    "toolchain/<name>/lib/clang/<version>/lib/windows/ to run it"
                )
            else:
                machine = getattr(os, "uname", lambda: None)()
                arch = "aarch64" if machine and machine.machine().lower() in (
                    "aarch64", "arm64") else "x86_64"
                detail = (
                    f"clang_rt.profile-{arch}.a; build the "
                    "nirqoba_pgo_profile_runtime target (vendored compiler-rt) "
                    "so <build>/lib/libclang_rt.profile-"
                    f"{arch}.a sits next to bin/nirqoba, or install a "
                    "compiler-rt runtime matching LLVM 23's raw-profile format"
                )
            return None, (
                f"skipped: this toolchain has no PGO profile runtime ({detail})"
            )
        return False, f"Instrumented build failed with exit {code}.\nStderr: {err}\nStdout: {out}"

    executable = pgo_dir / f"{source_file.stem}{platform_exe_suffix()}"
    if not executable.exists():
        return False, f"Instrumented build did not produce '{executable}'"

    # 2. Execute in the profile directory so default.profraw lands there.
    expected_program_exit = spec.get("expect_program_exit", 0)
    code, run_out, run_err = run_command([str(executable)], cwd=str(pgo_dir))
    if code != expected_program_exit:
        return False, (
            f"Instrumented program exited with {code}, expected {expected_program_exit}.\n"
            f"Stderr: {run_err}\nStdout: {run_out}"
        )
    ok, message = check_outputs(spec, run_out, run_err, "instrumented run")
    if not ok:
        return False, message

    # 3. The runtime must have written raw counters.
    profraw = pgo_dir / "default.profraw"
    if not profraw.exists() or profraw.stat().st_size == 0:
        return False, f"Profile runtime did not write a non-empty '{profraw}'"

    # 4. Merge the raw counters into the format LLVM's use pass expects.
    profdata_tool = find_llvm_profdata(compiler_exe)
    if profdata_tool is None:
        return False, "llvm-profdata was not found next to the compiler or in the toolchain"
    profdata = pgo_dir / "app.profdata"
    code, out, err = run_command(
        [str(profdata_tool), "merge", "-o", str(profdata), str(profraw)]
    )
    if code != 0 or not profdata.exists() or profdata.stat().st_size == 0:
        return False, f"llvm-profdata merge failed with exit {code}.\nStderr: {err}\nStdout: {out}"

    # 5. Inspect the optimized IR. A consumed profile adds function/branch
    #    metadata and removes the instrumentation counters.
    code, ir, err = run_command(
        [str(compiler_exe), "build", str(source_file), "--out-dir", str(pgo_dir),
         "--emit=llvm", f"--pgo-use={profdata}"] + extra_args
    )
    if code != 0:
        return False, f"Profile-use IR build failed with exit {code}.\nStderr: {err}\nStdout: {ir}"
    for needle in platform_entries(spec, "expect_ir_contains"):
        if needle not in ir:
            return False, f"Profile-use IR does not contain '{needle}'.\nGot:\n{ir}"
    for needle in platform_entries(spec, "expect_ir_not_contains"):
        if needle in ir:
            return False, f"Profile-use IR unexpectedly contains '{needle}'.\nGot:\n{ir}"

    # 6. Final optimized build and execution: the profile must not change the
    #    program's observable behaviour.
    code, out, err = run_command(
        [str(compiler_exe), "build", str(source_file), "--out-dir", str(pgo_dir),
         f"--pgo-use={profdata}"] + extra_args
    )
    if code != 0:
        return False, f"Profile-use build failed with exit {code}.\nStderr: {err}\nStdout: {out}"

    code, run_out, run_err = run_command([str(executable)], cwd=str(pgo_dir))
    if code != expected_program_exit:
        return False, (
            f"Profile-optimized program exited with {code}, expected {expected_program_exit}.\n"
            f"Stderr: {run_err}\nStdout: {run_out}"
        )
    return check_outputs(spec, run_out, run_err, "profile-optimized run")


def run_pgo_sample(case_dir, source_file, compiler_exe, temp_dir, spec):
    """Builds with a checked-in sample profile and verifies consumption.

    Sample profiles come from external samplers (perf, ETW, Instruments), so the
    fixture is checked in rather than generated. The test still proves the
    compiler loads the profile, records the sample mode, and preserves the
    program's observable behaviour.
    """
    profile_file = spec.get("profile_file", "app.sample")
    sample_path = case_dir / profile_file
    if not sample_path.exists():
        return False, f"Sample profile '{sample_path}' does not exist"

    extra_args = spec.get("args", [])
    sample_dir = temp_dir / f"pgo_sample_{case_dir.name}"
    sample_dir.mkdir(parents=True, exist_ok=True)

    # 1. Inspect the optimized IR to prove the profile was consumed.
    code, ir, err = run_command(
        [str(compiler_exe), "build", str(source_file),
         "--out-dir", str(sample_dir), "--emit=llvm",
         f"--pgo-sample={sample_path}"] + extra_args
    )
    if code != 0:
        return False, (
            f"Sample-profile IR build failed with exit {code}.\n"
            f"Stderr: {err}\nStdout: {ir}"
        )
    for needle in platform_entries(spec, "expect_ir_contains"):
        if needle not in ir:
            return False, f"Sample-profile IR does not contain '{needle}'.\nGot:\n{ir}"
    for needle in platform_entries(spec, "expect_ir_not_contains"):
        if needle in ir:
            return False, f"Sample-profile IR unexpectedly contains '{needle}'.\nGot:\n{ir}"

    # 2. Build and run the real program with the same profile.
    code, out, err = run_command(
        [str(compiler_exe), "build", str(source_file),
         "--out-dir", str(sample_dir), f"--pgo-sample={sample_path}"] + extra_args
    )
    if code != 0:
        return False, (
            f"Sample-profile build failed with exit {code}.\n"
            f"Stderr: {err}\nStdout: {out}"
        )

    executable = sample_dir / f"{source_file.stem}{platform_exe_suffix()}"
    if not executable.exists():
        return False, f"Sample-profile build did not produce '{executable}'"

    expected_program_exit = spec.get("expect_program_exit", 0)
    code, run_out, run_err = run_command([str(executable)], cwd=str(sample_dir))
    if code != expected_program_exit:
        return False, (
            f"Sample-profile program exited with {code}, expected "
            f"{expected_program_exit}.\nStderr: {run_err}\nStdout: {run_out}"
        )
    return check_outputs(spec, run_out, run_err, "sample-profile run")


def _stop_servers(servers):
    for process, _marker in servers:
        if process.poll() is None:
            if sys.platform == "win32":
                process.terminate()
            else:
                try:
                    os.killpg(process.pid, signal.SIGTERM)
                except (ProcessLookupError, PermissionError, OSError):
                    try:
                        process.terminate()
                    except OSError:
                        pass
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                _kill_process_tree(process)
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    pass
        for stream in (process.stdout, process.stderr):
            if stream is not None:
                try:
                    stream.close()
                except OSError:
                    pass
        if process.poll() is None:
            # The process ignored termination; last-resort tree kill.
            _kill_process_tree(process)
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                pass
    for _process, marker in servers:
        try:
            marker.unlink()
        except OSError:
            pass


def _start_servers(case_dir, temp_dir, spec):
    """Starts controlled local servers declared in an expect.json spec.

    Each entry is a command list. The tokens {python}, {repo}, {case} and
    {ready_file} are expanded, and the runner waits for the server to write
    its ready file before compiling or running the fixture. Servers are always
    terminated in the run_case wrapper's finally block.
    """
    repo_root = REPO_ROOT
    servers = []
    for index, entry in enumerate(spec.get("servers", [])):
        command = entry.get("command", []) if isinstance(entry, dict) else entry
        if not command:
            continue
        marker = temp_dir / f"server_ready_{index}.txt"
        try:
            marker.unlink()
        except OSError:
            pass
        resolved = []
        for token in command:
            if token == "{python}":
                resolved.append(sys.executable)
            else:
                expanded = token.replace("{repo}", str(repo_root))
                expanded = expanded.replace("{case}", str(case_dir.resolve()))
                expanded = expanded.replace("{ready_file}", str(marker))
                resolved.append(expanded)
        popen_kwargs = {}
        if sys.platform != "win32":
            popen_kwargs["start_new_session"] = True
        process = subprocess.Popen(
            resolved,
            cwd=str(case_dir),
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            encoding="utf-8",
            errors="replace",
            **popen_kwargs,
        )
        servers.append((process, marker))
        deadline = time.monotonic() + 20.0
        if _CASE_DEADLINE is not None:
            deadline = min(deadline, _CASE_DEADLINE)
        ready = False
        while time.monotonic() < deadline:
            if marker.exists():
                ready = True
                break
            code = process.poll()
            if code is not None:
                out, err = process.communicate()
                _stop_servers(servers)
                raise RuntimeError(
                    f"local server '{' '.join(resolved)}' exited with {code}.\n"
                    f"Stdout: {out}\nStderr: {err}"
                )
            time.sleep(0.05)
        if not ready:
            if _CASE_DEADLINE is not None and time.monotonic() >= _CASE_DEADLINE:
                reason = (
                    f"case exceeded its {_CASE_TIMEOUT:g}s per-case timeout "
                    "while waiting for local server"
                )
            else:
                reason = "did not become ready"
            _stop_servers(servers)
            raise RuntimeError(f"local server '{' '.join(resolved)}' {reason}")
    return servers


def run_case(case_dir, compiler_exe, temp_dir):
    expect_path = case_dir / "expect.json"
    if not expect_path.exists():
        return False, f"fixture is missing expect.json: {expect_path}"

    try:
        with open(expect_path, "r", encoding="utf-8") as f:
            spec = json.load(f)
        if not isinstance(spec, dict):
            return False, f"{expect_path}: top-level JSON value must be an object"
        unknown = sorted(set(spec) - ALLOWED_EXPECT_KEYS)
        if unknown:
            return False, f"unknown expect.json key(s): {', '.join(unknown)}"
    except Exception as error:
        return False, f"cannot read {expect_path}: {error}"
    allowed_platforms = spec.get("platforms")
    if allowed_platforms is not None and sys.platform not in allowed_platforms:
        return None, f"skipped: fixture targets {allowed_platforms}, host is {sys.platform}"

    servers = []
    try:
        if "{version}" in json.dumps(spec):
            spec = expand_version_tokens(spec, compiler_runtime_version(compiler_exe))
        servers = _start_servers(case_dir, temp_dir, spec)
        return run_case_with_spec(case_dir, compiler_exe, temp_dir, spec)
    except Exception as error:
        return False, f"{type(error).__name__}: {error}"
    finally:
        _stop_servers(servers)


def inject_default_warning_confirmation(extra_args, spec, mode):
    """Keeps automated compiler runs from blocking on a High-warning prompt.

    Fixtures that exercise stdin behavior or confirmation itself declare an
    explicit `stdin` value (even "") or pass their own `--warning-confirm`
    flag. For all other compiler invocations the default is inserted before
    the `--` program-argument separator so raw fixtures with program arguments
    stay valid too.
    """
    if spec.get("stdin") is not None:
        return
    if any(
        token == "--warning-confirm" or token.startswith("--warning-confirm=")
        for token in extra_args
    ):
        return
    if mode == "raw" and (
        not extra_args or extra_args[0] not in ("build", "run", "check", "test")
    ):
        return
    if mode == "raw":
        # The first raw token is the compiler command; keep the injected flag
        # before any source/program arguments, which may not be separated by
        # `--` in `run` fixtures.
        extra_args.insert(1, "--warning-confirm=never")
        return
    # Compiler options precede positional program arguments in build/run
    # fixtures; inserting at the front avoids a fixture's dash-leading program
    # argument ending option parsing before the confirmation policy is read.
    extra_args.insert(0, "--warning-confirm=never")


def run_case_with_spec(case_dir, compiler_exe, temp_dir, spec):
    mode = spec.get("mode", "build_and_run")
    extra_args = spec.get("args", [])
    # A fixture that spans modules keeps its companion modules in a directory of
    # its own, so the import has to be resolved by a search path rather than by
    # the directory the root file happens to sit in. Every directory the fixture
    # names is handed to the compiler as it is written: a path relative to the
    # fixture, resolved to an absolute one so the compiler's working directory
    # never decides what a fixture means.
    # They go before the argument separator: everything after `--` belongs to the
    # program, so a module path placed there would be handed to the fixture instead
    # of the compiler.
    for module_dir in reversed(spec.get("module_paths", [])):
        extra_args[0:0] = ["--module-path", str((case_dir / module_dir).resolve())]
    inject_default_warning_confirmation(extra_args, spec, mode)
    expected_exit = spec.get("expect_exit", 0)
    expected_stdout = spec.get("expect_stdout", None)
    expected_stderr_contains = spec.get("expect_stderr_contains", None)
    expected_stderr_not_contains = as_needle_list(spec.get("expect_stderr_not_contains"))
    expected_stdout_contains = platform_entries(spec, "expect_stdout_contains")
    expected_stdout_not_contains = platform_entries(spec, "expect_stdout_not_contains")
    source_file = case_dir / "main.nrqba"

    if not source_file.exists() and "source_file" in spec:
        source_file = Path(spec["source_file"])

    # A project fixture is a directory with a Nirqoba.toml. The project
    # commands read their manifest, entry point and dependencies from the
    # working directory, so a project case runs from the project root and names
    # no source file at all.
    project_cwd = None
    if "cwd" in spec:
        project_cwd = str((case_dir / spec["cwd"]).resolve())
    if mode in ("project_build", "project_run", "project_test"):
        project_cwd = str(case_dir / spec.get("project", "."))

    if mode == "pgo_roundtrip":
        return run_pgo_roundtrip(case_dir, source_file, compiler_exe, temp_dir, spec)
    if mode == "pgo_sample":
        return run_pgo_sample(case_dir, source_file, compiler_exe, temp_dir, spec)

    if spec.get("requires_vulkan") and not vulkan_driver_available():
        return None, (
            "skipped: no Vulkan ICD is installed on this machine, so the "
            "fixture cannot create an instance or a device")

    if spec.get("requires_console") and not win32_console_available():
        return None, (
            "skipped: this host cannot allocate a private Win32 console, "
            "so the real-console fixture cannot run")

    for pre_cmd in spec.get("pre_run", []):
        resolved_cmd = [sys.executable if tok == "{python}" else tok for tok in pre_cmd]
        pre_code, pre_out, pre_err = run_command(
            resolved_cmd,
            cwd=project_cwd if project_cwd else str(case_dir),
            env_overrides=spec.get("env"),
        )
        if pre_code != 0:
            return False, (
                f"pre_run command {resolved_cmd} failed with exit {pre_code}.\n"
                f"Stderr: {pre_err}\nStdout: {pre_out}"
            )

    cmd = [str(compiler_exe)]

    if mode == "build_and_run":
        cmd.extend(["run", str(source_file), "--out-dir", str(temp_dir)])
        cmd.extend(extra_args)
    elif mode == "build":
        cmd.extend(["build", str(source_file), "--out-dir", str(temp_dir)])
        cmd.extend(extra_args)
    elif mode == "check":
        cmd.extend(["check", str(source_file)])
        cmd.extend(extra_args)
    elif mode in ("assembly_check", "target_assembly"):
        cmd.extend(["build", str(source_file), "--out-dir", str(temp_dir)])
        cmd.extend(extra_args)
    elif mode == "project_build":
        cmd.extend(["build", "--out-dir", str(temp_dir)])
        cmd.extend(extra_args)
    elif mode == "project_run":
        cmd.extend(["run", "--out-dir", str(temp_dir)])
        cmd.extend(extra_args)
    elif mode == "project_test":
        cmd.extend(["test", "--out-dir", str(temp_dir)])
        cmd.extend(extra_args)
    elif mode == "raw":
        cmd.extend(extra_args)
    else:
        return False, f"Unknown mode: {mode}"

    code, out, err = run_command(cmd, cwd=project_cwd,
                                 stdin_text=spec.get("stdin"),
                                 env_overrides=spec.get("env"))

    if code != expected_exit:
        return False, f"Exit code mismatch: expected {expected_exit}, got {code}.\nStderr: {err}\nStdout: {out}"

    expected_error_code = spec.get("expect_error_code")
    if expected_error_code is not None:
        if not re.search(rf"(?<![A-Za-z0-9_]){re.escape(str(expected_error_code))}(?![A-Za-z0-9_])", err):
            return False, (
                f"Stderr does not contain error code {expected_error_code!r}.\nGot:\n{err}"
            )

    if expected_stdout is not None:
        normalized_out = out.replace("\r\n", "\n")
        normalized_exp = expected_stdout.replace("\r\n", "\n")
        if normalized_out != normalized_exp:
            return False, f"Stdout mismatch.\nExpected:\n{normalized_exp}\nGot:\n{normalized_out}"

    for needle in expected_stdout_contains:
        if needle not in out:
            return False, f"Stdout does not contain '{needle}'.\nGot:\n{out}"

    ordered = spec.get("expect_stdout_index_order")
    if ordered:
        position = -1
        for needle in ordered:
            found = out.find(needle, position + 1)
            if found < 0:
                return False, (
                    f"Stdout does not contain '{needle}' after position {position}.\nGot:\n{out}")
            position = found

    for needle in expected_stdout_not_contains:
        if needle in out:
            return False, f"Stdout unexpectedly contains '{needle}'.\nGot:\n{out}"

    if expected_stderr_contains is not None:
        for needle in as_needle_list(expected_stderr_contains):
            if needle not in err:
                return False, f"Stderr does not contain '{needle}'.\nGot:\n{err}"
    for needle in expected_stderr_not_contains:
        if needle in err:
            return False, f"Stderr unexpectedly contains '{needle}'.\nGot:\n{err}"
    expected_stderr = spec.get("expect_stderr", None)
    if expected_stderr is not None:
        normalized_err = err.replace("\r\n", "\n")
        normalized_exp = expected_stderr.replace("\r\n", "\n")
        if normalized_err != normalized_exp:
            return False, (
                f"Stderr mismatch.\nExpected:\n{normalized_exp}\nGot:\n{normalized_err}"
            )
    for needle, expected in spec.get("expect_stderr_counts", {}).items():
        actual = err.count(needle)
        if actual != expected:
            return False, (
                f"Stderr contains '{needle}' {actual} time(s), expected {expected}.\n"
                f"Got:\n{err}"
            )

    # Special check for MLIR proof
    expect_mlir = case_dir / "expect.mlir"
    if expect_mlir.exists() and mode == "build":
        with open(expect_mlir, "r", encoding="utf-8") as f:
            mlir_needles = [line.strip() for line in f if line.strip() and not line.startswith("//")]
        for needle in mlir_needles:
            if needle not in out:
                return False, f"MLIR output does not contain expected snippet: '{needle}'"

    # Code generation fixtures can assert on the IR the compiler produced. The
    # check builds again with --emit=llvm-raw, which stops before LLVM's own
    # passes could inline or delete the operations under test, so a count here
    # describes what lowering emitted rather than what survived optimization.
    asserts_ir = (spec.get("expect_ir_counts") or
                  spec.get("expect_ir_contains") is not None or
                  spec.get("expect_ir_contains_by_platform") is not None or
                  spec.get("expect_ir_not_contains") is not None or
                  spec.get("expect_ir_not_contains_by_platform") is not None)
    if asserts_ir and mode in ("build", "build_and_run", "assembly_check", "target_assembly"):
        ir_code, ir_out, ir_err = run_command(
            [str(compiler_exe), "build", str(source_file),
             "--out-dir", str(temp_dir), "--emit=llvm-raw"] + extra_args
        )
        if ir_code != 0:
            return False, (
                f"IR emission failed with exit {ir_code}.\nStderr: {ir_err}\nStdout: {ir_out}"
            )
        for needle in platform_entries(spec, "expect_ir_contains"):
            if needle not in ir_out:
                return False, f"Emitted IR does not contain '{needle}'.\nGot:\n{ir_out}"
        for needle in platform_entries(spec, "expect_ir_not_contains"):
            if needle in ir_out:
                return False, f"Emitted IR unexpectedly contains '{needle}'.\nGot:\n{ir_out}"
        for needle, expected in spec.get("expect_ir_counts", {}).items():
            actual = ir_out.count(needle)
            if actual != expected:
                return False, (
                    f"Emitted IR contains '{needle}' {actual} time(s), expected "
                    f"{expected}.\nGot:\n{ir_out}"
                )

    # The checks above describe what lowering emitted. LLVM's own passes then
    # inline, promote, unroll and vectorize that IR, so a fixture that claims one
    # of those transforms has to assert on the optimized module instead. The
    # second build stops after the LLVM pipeline (--emit=llvm), which is the
    # module handed to the target machine.
    asserts_optimized = (spec.get("expect_optimized_ir_counts") or
                         spec.get("expect_optimized_ir_contains") is not None or
                         spec.get("expect_optimized_ir_contains_by_platform") is not None or
                         spec.get("expect_optimized_ir_not_contains") is not None or
                         spec.get("expect_optimized_ir_not_contains_by_platform") is not None)
    if asserts_optimized and mode in ("build", "build_and_run", "assembly_check", "target_assembly"):
        opt_code, opt_out, opt_err = run_command(
            [str(compiler_exe), "build", str(source_file),
             "--out-dir", str(temp_dir), "--emit=llvm"] + extra_args
        )
        if opt_code != 0:
            return False, (
                f"Optimized IR emission failed with exit {opt_code}.\nStderr: {opt_err}\nStdout: {opt_out}"
            )
        for needle in platform_entries(spec, "expect_optimized_ir_contains"):
            if needle not in opt_out:
                return False, (
                    f"Optimized IR does not contain '{needle}'.\nGot:\n{opt_out}"
                )
        for needle in platform_entries(spec, "expect_optimized_ir_not_contains"):
            if needle in opt_out:
                return False, (
                    f"Optimized IR unexpectedly contains '{needle}'.\nGot:\n{opt_out}"
                )
        for needle, expected in spec.get("expect_optimized_ir_counts", {}).items():
            actual = opt_out.count(needle)
            if actual != expected:
                return False, (
                    f"Optimized IR contains '{needle}' {actual} time(s), expected "
                    f"{expected}.\nGot:\n{opt_out}"
                )

    # Compiler-owned temporary artifacts: `run` normally removes the
    # executable and object it generated. `build` publishes them.
    for name in spec.get("expect_no_files", []):
        candidate = temp_dir / map_platform_artifact_name(name)
        if candidate.exists():
            return False, f"Expected temporary artifact '{candidate}' to be removed"
    for name in spec.get("expect_files", []):
        candidate = temp_dir / map_platform_artifact_name(name)
        if not candidate.exists():
            return False, f"Expected artifact '{candidate}' was not produced"

    # Special check for COFF object header if requested
    if spec.get("check_coff_header", False) and sys.platform == "win32":
        stem = source_file.stem
        obj_file = temp_dir / f"{stem}{platform_obj_suffix()}"
        if not obj_file.exists():
            return False, f"Expected object file '{obj_file}' was not produced"
        valid, msg = check_coff_header(obj_file)
        if not valid:
            return False, f"COFF header check failed: {msg}"

    # Disassemble the object to prove the selected profile controls instruction
    # selection. Portable must stay on the baseline; explicit wides must use
    # the wider registers they requested.
    if mode in ("assembly_check", "target_assembly"):
        obj_file = temp_dir / f"{source_file.stem}{platform_obj_suffix()}"
        if not obj_file.exists():
            return False, f"Expected object file '{obj_file}' was not produced"

        objdump = find_llvm_objdump(compiler_exe)
        if objdump is None:
            return False, "llvm-objdump was not found next to the compiler or in the toolchain"

        dump_code, dump, dump_err = run_command(
            [str(objdump), "-d", "--no-show-raw-insn", str(obj_file)]
        )
        if dump_code != 0:
            return False, f"llvm-objdump failed: {dump_err}"

        for needle in spec.get("expect_asm_contains", []):
            if needle not in dump:
                return False, f"Disassembly does not contain '{needle}'.\nGot:\n{dump}"
        for needle in spec.get("expect_asm_not_contains", []):
            if needle in dump:
                return False, f"Disassembly unexpectedly contains '{needle}'.\nGot:\n{dump}"

    return True, "PASSED"


def discover_cases(case_roots):
    """Discovers fixture directories under each (root, relative-prefix) pair.

    A fixture is any directory that owns an `expect.json` or a `main.nrqba`.
    Directories nested inside another fixture (for example a project's `src`
    module directory or a multi-module fixture's helper folder) belong to the
    outer fixture and are not separate cases. A directory with `main.nrqba`
    but no `expect.json` is still discovered so it fails instead of silently
    dropping out of the gate.
    """
    discovered = []
    for root, prefix in case_roots:
        expect_dirs = {path.parent for path in root.glob("**/expect.json")}
        main_dirs = {path.parent for path in root.glob("**/main.nrqba")}
        kept = []
        kept_str = set()
        # A directory with its own expect.json is always a fixture, even when
        # it sits inside another fixture's directory. A directory with only
        # main.nrqba is a fixture only when it is not nested inside another
        # fixture (a project's src/ or a multi-module test helper).
        for case in sorted(expect_dirs | main_dirs, key=lambda p: (len(p.parts), str(p))):
            if case not in expect_dirs and any(
                str(parent) in kept_str for parent in case.parents
            ):
                continue
            kept.append(case)
            kept_str.add(str(case))
        for case in sorted(kept):
            discovered.append((case, prefix + case.relative_to(root).as_posix()))
    return discovered


def main():
    # Diagnostics can include non-ASCII program output (for example Unicode
    # paths). On Windows the default console/pipe encoding is a legacy code
    # page, so force UTF-8 with replacement to keep a failing case from
    # crashing the whole runner while formatting its message.
    for stream in (sys.stdout, sys.stderr):
        reconfigure = getattr(stream, "reconfigure", None)
        if reconfigure is not None:
            reconfigure(encoding="utf-8", errors="replace")

    parser = argparse.ArgumentParser(description="Nirqoba Integration Test Runner")
    parser.add_argument("--compiler", required=True, help="Path to nirqoba.exe")
    parser.add_argument("--configuration", default="RelWithDebInfo", help="Build configuration")
    parser.add_argument("--skip-memory-model", action="store_true",
                        help="Run only tests/integration, not tests/memory_model")
    parser.add_argument("--filter", metavar="REGEX", default=None,
                        help="Only run cases whose relative path matches this "
                             "regular expression (Python re.search). Applied "
                             "deterministically after discovery.")
    parser.add_argument("--timeout", type=float, default=120.0, metavar="SECONDS",
                        help="Per-case timeout in seconds; a case that exceeds it "
                             "fails (default: 120). Use 0 to disable.")
    args = parser.parse_args()

    if args.timeout < 0:
        parser.error("--timeout must be zero or positive")
    filter_pattern = None
    if args.filter is not None:
        try:
            filter_pattern = re.compile(args.filter)
        except re.error as error:
            parser.error(f"invalid --filter regular expression: {error}")

    compiler_exe = Path(args.compiler).resolve()
    if not compiler_exe.exists():
        print(f"Error: Compiler executable not found at '{compiler_exe}'")
        sys.exit(1)

    repo_root = Path(__file__).parent.parent.resolve()
    integration_dir = repo_root / "tests" / "integration"

    if not integration_dir.exists():
        print(f"Error: Integration tests directory '{integration_dir}' not found")
        sys.exit(1)

    # The file fixtures share a scratch directory under build/. A fresh
    # checkout has no such directory, and a run that failed part-way through
    # can leave test-owned entries behind, so prepare it here instead of
    # relying on leftovers from an earlier local run.
    scratch_root = repo_root / "build" / "tmp-969"
    scratch_root.mkdir(parents=True, exist_ok=True)
    for leftover in (scratch_root / "scratch", scratch_root / "handle.txt",
                     scratch_root / "absent.txt"):
        if leftover.is_dir():
            shutil.rmtree(leftover, ignore_errors=True)
        elif leftover.exists():
            try:
                leftover.unlink()
            except OSError:
                pass

    # Memory-model cases use the same expect.json schema. Keeping them in their
    # own root makes the Phase 2 ownership suite readable without excluding it
    # from a full run.
    case_roots = [(integration_dir, "")]
    memory_model_dir = repo_root / "tests" / "memory_model"
    if memory_model_dir.exists() and not args.skip_memory_model:
        case_roots.append((memory_model_dir, "memory_model/"))

    all_cases = discover_cases(case_roots)

    if filter_pattern is not None:
        cases = [
            (case, rel_name)
            for case, rel_name in all_cases
            if filter_pattern.search(rel_name)
        ]
        print(f"Selected {len(cases)} of {len(all_cases)} cases matching "
              f"'{args.filter}'.")
        if not cases:
            print("Error: --filter matched zero test cases.")
            sys.exit(1)
    else:
        cases = all_cases
        print(f"Discovered {len(cases)} integration and memory-model cases.")
    passed = 0
    failed = 0
    skipped = []

    # mkdtemp rather than TemporaryDirectory: on Windows a fixture that
    # spawned a short-lived child can leave an executable mapped for a moment
    # after the last test, and TemporaryDirectory's cleanup would then raise
    # out of the `with` and lose the summary. remove_tree retries and tolerates
    # a stubborn leftover.
    temp_path = Path(tempfile.mkdtemp(prefix="nirqoba-tests-"))
    try:
        for case, rel_name in cases:
            # Each case owns its artifact directory. Artifact-presence checks
            # must not see files a previous case deliberately kept.
            case_temp = temp_path / rel_name
            case_temp.mkdir(parents=True, exist_ok=True)
            print(f"Testing {rel_name}... ", end="", flush=True)
            try:
                with case_timeout(args.timeout):
                    ok, msg = run_case(case, compiler_exe, case_temp)
            except Exception as error:
                ok, msg = False, f"{type(error).__name__}: {error}"
            finally:
                remove_tree(case_temp)
            if ok is None:
                print("SKIP")
                skipped.append((rel_name, msg))
            elif ok:
                print("PASS")
                passed += 1
            else:
                print("FAIL")
                print(f"  {msg}")
                failed += 1
    finally:
        remove_tree(temp_path)
        remove_tree(scratch_root / "scratch")

    print("=" * 60)
    for rel_name, reason in skipped:
        print(f"Skipped {rel_name}: {reason}")
    print(f"Total: {len(cases)} | Passed: {passed} | "
          f"Failed: {failed} | Skipped: {len(skipped)}")
    if failed > 0 or passed == 0:
        if passed == 0 and failed == 0:
            print("Error: no test cases passed (all selected cases were skipped).")
        sys.exit(1)
    sys.exit(0)


if __name__ == "__main__":
    main()
