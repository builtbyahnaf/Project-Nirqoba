#include "nirqoba/CLI/Driver.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string_view>
#include <system_error>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "nirqoba/Backend/TargetInfo.h"
#include "nirqoba/Diagnostics/Diagnostic.h"
#include "nirqoba/Diagnostics/DiagnosticRenderer.h"
#include "nirqoba/Driver/ProcessRunner.h"
#include "nirqoba/Driver/TemporaryArtifact.h"
#include "nirqoba/Platform/TargetPlatform.h"
#include "nirqoba/Project/ProjectGraph.h"
#include "nirqoba/SupplyChain/ArtifactManifest.h"
#include "nirqoba/SupplyChain/Attestation.h"
#include "nirqoba/SupplyChain/AuditEmitter.h"
#include "nirqoba/SupplyChain/BuildProvenance.h"
#include "nirqoba/SupplyChain/Digest.h"
#include "nirqoba/SupplyChain/EvidenceIO.h"
#include "nirqoba/SupplyChain/Lockfile.h"
#include "nirqoba/SupplyChain/Policy.h"
#include "nirqoba/SupplyChain/RollbackState.h"
#include "nirqoba/SupplyChain/Signature.h"
#include "nirqoba/Version.h"

namespace nirq {
using namespace std;
namespace {

namespace fs = filesystem;

static void print_version() {
  cout << "Nirqoba version " << NIRQOBA_VERSION_LABEL << "\n\n"
            << "Copyright (c) Muhammad Tahmid Ahnaf\n\n"
            << "This project is dual-licensed under both the MIT License and the "
               "Apache License, Version 2.0 with LLVM Exceptions.\n\n"
            << "Using LLVM/MLIR: version " << NIRQOBA_LLVM_VERSION << "\n"
            << "Variant target: " << NIRQOBA_DEFAULT_TARGET_TRIPLE << "\n";
}

static void print_general_help() {
  cout << "Usage: nirqoba <command> <file.nrqba>... [options]\n\n"
            << "Commands:\n"
            << "  build [files...]     Compile Nirqoba source code or a project\n"
            << "  run   [files...]     Compile and run a program or a project\n"
            << "  check [files...]     Check source code for syntax and semantic errors\n"
            << "  test                 Build and run every program under tests/\n"
            << "  new   <dir>          Create a new multi-module project from the template\n"
            << "  target               Print the resolved target and host platform\n"
            << "  lock                 Write a deterministic Nirqoba.lock for the project\n"
            << "  sign   <payload> -o <sig> --key-file <key>\n"
            << "                       Sign a payload file with HMAC-SHA256\n"
            << "  verify <artifact>    Verify an artifact against provenance, attestation,\n"
            << "                       signature, lockfile and rollback evidence\n"
            << "  version              Print compiler version and target information\n"
            << "  help [command]       Show help for a command\n\n"
            << "Global options:\n"
            << "  -h, --help           Show help message\n"
            << "  --version            Show version information\n"
            << "  --warnings=<spec>    Select warnings (see 'nirqoba help warnings')\n"
            << "  --warning-level=<l>  Minimum warning level: low, medium, high\n"
            << "  --no-warnings        Disable all warnings\n"
            << "  --warning-confirm=<m> High-warning prompt: auto, always, never\n"
            << "  --nve-policy=<mode>  NVE provenance reporting: advisory (default), enforce\n"
            << "  --nve-trust-policy=<mode>  NVE FFI/dep trust: advisory (default), strict\n"
            << "  --nve-strict-trust   Shorthand for --nve-trust-policy=strict\n"
            << "  --nve-trust-min=<level>    Minimum required trust level under strict policy\n"
            << "  --nve-ffi-metadata=<path>  Load NVE-FFI-CONTRACT-V1 or NVE-DEP-META-V1 file\n"
            << "  --message-format=<fmt> Diagnostic format: human (default), json\n"
            << "  --dep-info <path>    Write the source files read to <path>\n";
}

static void print_warning_help() {
  cout << "Warning options:\n"
            << "  --warnings=<spec>       Comma-separated selection spec. A baseline\n"
            << "                          keyword (all, none, low, medium, high) sets\n"
            << "                          the threshold; +CODE or CODE enables one\n"
            << "                          warning; -CODE disables one. A spec with only\n"
            << "                          warning codes selects exactly those codes.\n"
            << "                          Examples: --warnings=high\n"
            << "                                    --warnings=high,+NRQ4003,-NRQ4001\n"
            << "                                    --warnings=NRQ4001,NRQ4002\n"
            << "  --warning-level=<l>     Set the minimum level: low, medium, high\n"
            << "  --no-warnings           Disable every warning\n"
            << "  --ignore-warnings       Hide warning output for this invocation only\n"
            << "                          (analysis, errors, JSON and enforcement stay)\n"
            << "  --nve-policy=<mode>     NVE provenance reporting policy:\n"
            << "                          advisory - security warnings, compile succeeds (default)\n"
            << "                          enforce  - security warning becomes NRQ3060 error\n"
            << "                          Explicit verify/reject clauses are always enforced.\n"
            << "  --warning-confirm=<m>   High-severity warning prompt policy:\n"
            << "                          auto   - prompt only on an interactive terminal\n"
            << "                          always - prompt even with redirected stdin\n"
            << "                          never  - never prompt; continue automatically\n\n"
            << "Warning levels:\n"
            << "  Low     stylistic cleanup (NRQ4003 duplicate selective import)\n"
            << "  Medium  likely redundant syntax (NRQ4002 self-alias import)\n"
            << "  High    deprecated qualification (NRQ4001 redundant module prefix)\n\n"
            << "High-severity warnings prompt for confirmation when stdin is a\n"
            << "terminal. Answer Y to continue anyway or N to abort with exit code 5.\n"
            << "Non-interactive builds should pass --warning-confirm=never or use\n"
            << "the default auto policy with redirected or closed stdin.\n";
}

static void print_command_help(string_view cmd) {
  if (cmd == "warnings") {
    print_warning_help();
    return;
  }
  if (cmd == "build") {
    cout << "Usage: nirqoba build <file.nrqba>... [options]\n\n"
              << "Options:\n"
              << "  -o <path>            Output executable or object file path\n"
              << "  --out-dir <dir>      Directory to place output artifacts\n"
              << "  --module-path <dir>  Extra directory searched for imported modules\n"
              << "  --emit=<kind>        Emit intermediate stage and stop\n"
              << "                       Kinds: ast, layout, tir, mlir, llvm, llvm-raw, obj\n"
              << "  -O<level>            Optimization level: -O0, -O1, -O2, -O3,\n"
              << "                       -Os, -Oz (default: -O2)\n"
              << "  --opt-level=<level>  Long form of -O<level> (0-3, s, z)\n"
              << "  --ipo=<mode>         Interprocedural optimization: standard,\n"
              << "                       aggressive, minimal (default: standard)\n"
              << "  --pgo-generate       Instrument for profile generation\n"
              << "  --pgo-use=<file>     Optimize with a merged instrumentation profile\n"
              << "  --pgo-sample=<file>  Optimize with an LLVM sample profile\n"
              << "  --pgo-cold=<mode>    Cold-function treatment: default, optsize,\n"
              << "                       minsize, optnone (default: default)\n"
              << "  --target-profile=<p> Target profile: portable, native, explicit\n"
              << "                       (default: inferred; portable without target flags)\n"
              << "  --target <triple>    Explicit target triple (e.g. x86_64-pc-windows-msvc)\n"
              << "  --target-cpu <cpu>   Target CPU model, or 'native' for the host\n"
              << "  --target-features <f> LLVM target feature string (e.g. +avx2)\n"
              << "  --native             Shorthand for --target-profile=native\n"
              << "  --capability=<+|->name Override the compile-time capability set\n"
              << "                       (e.g. --capability=-terminal, --capability=+ffi)\n"
              << "  --cfg-symbol=<name>  Add a compile-time configuration symbol read by\n"
              << "                       @cfg(config(\"name\")) (repeatable)\n"
              << "  --remarks[=mode]     Print LLVM optimization remarks to stderr;\n"
              << "                       mode is 'all', 'missed', or a pass name\n"
              << "                       (e.g. loop-vectorize)\n"
              << "  --fast-math          Allow FP reassociation and FMA contraction\n"
              << "  --inspect-cdmm       Report every automated memory decision to\n"
              << "                       stderr: site, strategy and why\n"
              << "  --debug              Emit LLVM debug metadata (!dbg, CU, subprograms)\n"
              << "                       and preserve TIR/MLIR source locations\n"
              << "  --debug-enabled      Development configuration: link the debug\n"
              << "                       runtime and emit GC instrumentation (tags,\n"
              << "                       events) for dev tooling\n"
              << "  --link-lib <name>    Link an additional system or static library\n"
              << "                       (e.g. user32, gdi32; adds .lib if omitted)\n"
              << "  --link-search-path <dir> Add a directory searched for libraries\n"
              << "                       (repeatable; passed as /LIBPATH or -L)\n"
              << "  --link-arg <arg>     Pass a raw flag directly to the system linker\n"
              << "  --warnings=<spec>    Warning selection (see 'nirqoba help warnings')\n"
              << "  --warning-level=<l>  Minimum warning level: low, medium, high\n"
              << "  --no-warnings        Disable all warnings\n"
              << "  --ignore-warnings    Hide warning output for this invocation only\n"
              << "  --warning-confirm=<m> High-warning prompt: auto, always, never\n"
              << "  --message-format=<fmt> Diagnostic format: human (default), json\n"
              << "  --dep-info <path>    Write the source files read to <path>\n"
              << "  --provenance <path>  Write canonical build provenance after success\n"
              << "  --attestation <path> Write an attestation bound to provenance\n"
              << "                       (requires --provenance)\n"
              << "  --signature <path>   Write an HMAC-SHA256 signature over the\n"
              << "                       provenance text (requires --key-file)\n"
              << "  --key-file <path>    Raw HMAC key file (16..64 bytes)\n"
              << "  --policy <path>      Enforce a NIRQOBA-POLICY-V1 policy\n"
              << "  --lockfile <path>    Verify this lockfile (default: Nirqoba.lock)\n"
              << "  --require-lockfile   Require a lockfile for project builds\n"
              << "  --rollback-state <path> Check and update authenticated rollback state\n"
              << "  --product <name>     Rollback product name (default: nirqoba)\n"
              << "  --version <version>  Rollback candidate version\n"
              << "  --verbose            Enable verbose output\n";
  } else if (cmd == "run") {
    cout << "Usage: nirqoba run <file.nrqba>... [options] [-- <args>...]\n\n"
              << "Options:\n"
              << "  --keep-artifacts     Keep the generated executable and object\n"
              << "                       (the default removes them after the run)\n"
              << "  --out-dir <dir>      Directory for temporary build artifacts\n"
              << "  --module-path <dir>  Extra directory searched for imported modules\n"
              << "  -O<level>            Optimization level (default: -O2)\n"
              << "  --ipo=<mode>         Interprocedural optimization: standard,\n"
              << "                       aggressive, minimal (default: standard)\n"
              << "  --pgo-generate       Instrument for profile generation\n"
              << "  --pgo-use=<file>     Optimize with a merged instrumentation profile\n"
              << "  --pgo-sample=<file>  Optimize with an LLVM sample profile\n"
              << "  --pgo-cold=<mode>    Cold-function treatment: default, optsize,\n"
              << "                       minsize, optnone (default: default)\n"
              << "  --target-profile=<p> Target profile: portable, native, explicit\n"
              << "  --target <triple>    Explicit target triple\n"
              << "  --target-cpu <cpu>   Target CPU model, or 'native'\n"
              << "  --target-features <f> LLVM target feature string\n"
              << "  --native             Shorthand for --target-profile=native\n"
              << "  --capability=<+|->name Override the compile-time capability set\n"
              << "  --cfg-symbol=<name>  Add a compile-time configuration symbol read by\n"
              << "                       @cfg(config(\"name\")) (repeatable)\n"
              << "  --remarks[=mode]     Print LLVM optimization remarks to stderr;\n"
              << "                       mode is 'all', 'missed', or a pass name\n"
              << "                       (e.g. loop-vectorize)\n"
              << "  --fast-math          Allow FP reassociation and FMA contraction\n"
              << "  --inspect-cdmm       Report every automated memory decision to\n"
              << "                       stderr: site, strategy and why\n"
              << "  --debug              Emit LLVM debug metadata (!dbg, CU, subprograms)\n"
              << "                       and preserve TIR/MLIR source locations\n"
              << "  --debug-enabled      Development configuration: link the debug\n"
              << "                       runtime and emit GC instrumentation\n"
              << "  --link-lib <name>    Link an additional system or static library\n"
              << "  --link-search-path <dir> Add a directory searched for libraries\n"
              << "                       (repeatable; passed as /LIBPATH or -L)\n"
              << "  --link-arg <arg>     Pass a raw flag directly to the system linker\n"
              << "  --warnings=<spec>    Warning selection (see 'nirqoba help warnings')\n"
              << "  --warning-level=<l>  Minimum warning level: low, medium, high\n"
              << "  --no-warnings        Disable all warnings\n"
              << "  --ignore-warnings    Hide warning output for this invocation only\n"
              << "  --warning-confirm=<m> High-warning prompt: auto, always, never\n"
              << "  --message-format=<fmt> Diagnostic format: human (default), json\n"
              << "  --dep-info <path>    Write the source files read to <path>\n"
              << "  --verbose            Enable verbose output\n";
  } else if (cmd == "check") {
    cout << "Usage: nirqoba check <file.nrqba>... [options]\n\n"
              << "Options:\n"
              << "  --module-path <dir>  Extra directory searched for imported modules\n"
              << "  --emit=<kind>        Emit checked stage (ast or tir)\n"
              << "  --target-profile=<p> Target profile: portable, native, explicit\n"
              << "  --target <triple>    Explicit target triple\n"
              << "  --target-cpu <cpu>   Target CPU model, or 'native'\n"
              << "  --target-features <f> LLVM target feature string\n"
              << "  --capability=<+|->name Override the compile-time capability set\n"
              << "  --cfg-symbol=<name>  Add a compile-time configuration symbol read by\n"
              << "                       @cfg(config(\"name\")) (repeatable)\n"
              << "  --debug              Enable relocatable Rust-style diagnostics and TIR locations\n"
              << "  --debug-enabled      Enable relocatable Rust-style diagnostics and TIR locations\n"
              << "  --warnings=<spec>    Warning selection (see 'nirqoba help warnings')\n"
              << "  --warning-level=<l>  Minimum warning level: low, medium, high\n"
              << "  --no-warnings        Disable all warnings\n"
              << "  --ignore-warnings    Hide warning output for this invocation only\n"
              << "  --warning-confirm=<m> High-warning prompt: auto, always, never\n"
              << "  --message-format=<fmt> Diagnostic format: human (default), json\n"
              << "  --dep-info <path>    Write the source files read to <path>\n";
  } else if (cmd == "test") {
    cout << "Usage: nirqoba test [options] [-- <args>...]\n\n"
              << "Builds and runs every program under the current project's\n"
              << "tests/ tree. A project is a directory with a Nirqoba.toml.\n"
              << "Arguments after '--' are forwarded to each test executable.\n\n"
              << "Options:\n"
              << "  --warnings=<spec>    Warning selection (see 'nirqoba help warnings')\n"
              << "  --warning-level=<l>  Minimum warning level: low, medium, high\n"
              << "  --no-warnings        Disable all warnings\n"
              << "  --ignore-warnings    Hide warning output for this invocation only\n"
              << "  --warning-confirm=<m> High-warning prompt: auto, always, never\n";
  } else if (cmd == "target") {
    cout << "Usage: nirqoba target [options]\n\n"
              << "Prints the resolved target and host platform: triple, OS,\n"
              << "architecture, ABI, byte order, pointer width, capabilities and\n"
              << "whether cross-target executable linking is supported.\n\n"
              << "Options:\n"
              << "  --target-profile=<p> Target profile: portable, native, explicit\n"
              << "  --target <triple>    Explicit target triple\n"
              << "  --target-cpu <cpu>   Target CPU model, or 'native'\n"
              << "  --target-features <f> LLVM target feature string\n"
              << "  --native             Shorthand for --target-profile=native\n"
              << "  --capability=<+|->name Override the compile-time capability set\n"
              << "  --cfg-symbol=<name>  Add a compile-time configuration symbol read by\n"
              << "                       @cfg(config(\"name\")) (repeatable)\n"
              << "  --message-format=<fmt> Diagnostic format: human (default), json\n"
              << "  --verbose            Enable verbose output\n";
  } else if (cmd == "new") {
    cout << "Usage: nirqoba new <dir>\n\n"
              << "Creates <dir> with Nirqoba.toml, src/main.nrqba,\n"
              << "src/greeting.nrqba and a README.\n"
              << "The directory must be new or empty.\n";
  } else if (cmd == "lock") {
    cout << "Usage: nirqoba lock [options]\n\n"
              << "Writes a deterministic NIRQOBA-LOCK-V1 lockfile for the project in\n"
              << "the current directory (which must contain Nirqoba.toml). The\n"
              << "lockfile records the content tree digest of the root project and\n"
              << "every path dependency.\n\n"
              << "Options:\n"
              << "  --lockfile <path>    Write to <path> instead of Nirqoba.lock\n"
              << "  --policy <path>      Load a NIRQOBA-POLICY-V1 policy (require_audit)\n"
              << "  --message-format=<fmt> Diagnostic format: human (default), json\n"
              << "  --verbose            Enable verbose output\n";
  } else if (cmd == "sign") {
    cout << "Usage: nirqoba sign <payload> -o <signature> --key-file <key>\n\n"
              << "Signs one payload file with HMAC-SHA256 and writes a canonical\n"
              << "NIRQOBA-SIGNATURE-V1 envelope. The key file must contain 16..64\n"
              << "raw bytes; key bytes are never printed or stored in the envelope.\n\n"
              << "Options:\n"
              << "  -o <path>            Output signature envelope path (required)\n"
              << "  --key-file <path>    Raw HMAC key file (required)\n"
              << "  --message-format=<fmt> Diagnostic format: human (default), json\n"
              << "  --verbose            Enable verbose output\n";
  } else if (cmd == "verify") {
    cout << "Usage: nirqoba verify <artifact> [options]\n\n"
              << "Verifies an artifact against the supplied supply-chain evidence:\n"
              << "provenance binding, attestation, signature, lockfile and rollback\n"
              << "state. Every check that is requested (or required by --policy) is\n"
              << "enforced; absence of evidence fails closed when a policy requires it.\n\n"
              << "Options:\n"
              << "  --provenance <path>  Provenance document bound to the artifact\n"
              << "  --attestation <path> Attestation to verify (requires --provenance)\n"
              << "  --signature <path>   Signature envelope over the provenance\n"
              << "                       (requires --provenance and --trust-store)\n"
              << "  --trust-store <path> Trust store for signature verification\n"
              << "  --key-file <path>    HMAC key file (for HMAC signatures or\n"
              << "                       rollback state verification)\n"
              << "  --policy <path>      NIRQOBA-POLICY-V1 policy to enforce\n"
              << "  --lockfile <path>    Lockfile to check (default: ./Nirqoba.lock when\n"
              << "                       a project manifest is present)\n"
              << "  --require-lockfile   Fail when no lockfile can be checked\n"
              << "  --rollback-state <path> Authenticated rollback state to check\n"
              << "  --product <name>     Rollback product name (default: nirqoba)\n"
              << "  --version <version>  Rollback candidate version\n"
              << "  --message-format=<fmt> Diagnostic format: human (default), json\n"
              << "  --verbose            Enable verbose output\n";
  } else {
    print_general_help();
  }
}

static bool parse_emit_kind(string_view str, EmitKind& kind) {
  if (str == "ast")  { kind = EmitKind::Ast; return true; }
  if (str == "layout") { kind = EmitKind::Layout; return true; }
  if (str == "tir")  { kind = EmitKind::Tir; return true; }
  if (str == "mlir") { kind = EmitKind::Mlir; return true; }
  if (str == "llvm") { kind = EmitKind::Llvm; return true; }
  if (str == "llvm-raw") { kind = EmitKind::LlvmRaw; return true; }
  if (str == "obj")  { kind = EmitKind::Obj; return true; }
  return false;
}

static string lower_ascii(string_view text) {
  string result;
  result.reserve(text.size());
  for (const char ch : text) {
    result.push_back(static_cast<char>(
        std::tolower(static_cast<unsigned char>(ch))));
  }
  return result;
}

static string trim_ascii(string_view text) {
  size_t begin = 0;
  size_t end = text.size();
  while (begin < end &&
         std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
    ++begin;
  }
  while (end > begin &&
         std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
    --end;
  }
  return string(text.substr(begin, end - begin));
}

static string catalog_warning_code(string_view raw, string& error_message) {
  const string trimmed = trim_ascii(raw);
  const WarningDescriptor* descriptor = find_warning_descriptor(trimmed);
  if (descriptor == nullptr) {
    error_message = "unknown warning code '" + trimmed +
                    "'; run 'nirqoba help warnings' for the catalog";
    return {};
  }
  return string(descriptor->code);
}

static void set_warning_baseline(WarningFilter& filter, WarningLevel level,
                                 bool enabled) {
  filter.enabled = enabled;
  filter.minimum_level = level;
  filter.selection_only = false;
  filter.selected_codes.clear();
  filter.disabled_codes.clear();
}

// Applies one --warnings specification. Baseline keywords reset the policy;
// only-positive specifications select exactly the named codes; a trailing or
// leading sign adds/removes codes relative to the current policy.
static bool apply_warning_spec(const string& raw_spec, WarningFilter& filter,
                               string& error_message) {
  if (trim_ascii(raw_spec).empty()) {
    error_message = "empty warning specification";
    return false;
  }
  bool has_baseline = false;
  bool baseline_enabled = true;
  WarningLevel baseline_level = WarningLevel::Low;
  vector<string> positive;
  vector<string> negative;

  size_t start = 0;
  while (start <= raw_spec.size()) {
    const size_t comma = raw_spec.find(',', start);
    const string_view piece =
        comma == string::npos
            ? string_view(raw_spec).substr(start)
            : string_view(raw_spec).substr(start, comma - start);
    const string token = trim_ascii(piece);
    if (token.empty()) {
      error_message = "empty token in warning specification '" + raw_spec + "'";
      return false;
    }
    const string lowered = lower_ascii(token);
    if (lowered == "all") {
      has_baseline = true;
      baseline_enabled = true;
      baseline_level = WarningLevel::Low;
    } else if (lowered == "none") {
      has_baseline = true;
      baseline_enabled = false;
      baseline_level = WarningLevel::Low;
    } else if (lowered == "low" || lowered == "medium" ||
               lowered == "med" || lowered == "high") {
      WarningLevel level = WarningLevel::Low;
      parse_warning_level(lowered, level);
      has_baseline = true;
      baseline_enabled = true;
      baseline_level = level;
    } else if (token[0] == '+' || token[0] == '-') {
      if (token.size() == 1) {
        error_message = "missing warning code after '" + token + "'";
        return false;
      }
      const string code =
          catalog_warning_code(string_view(token).substr(1), error_message);
      if (code.empty()) return false;
      if (token[0] == '+')
        positive.push_back(code);
      else
        negative.push_back(code);
    } else {
      const string code = catalog_warning_code(token, error_message);
      if (code.empty()) return false;
      positive.push_back(code);
    }
    if (comma == string::npos) break;
    start = comma + 1;
  }

  const bool has_positive = !positive.empty();
  const bool has_negative = !negative.empty();
  if (has_baseline) {
    set_warning_baseline(filter, baseline_level, baseline_enabled);
    for (const string& code : positive) filter.selected_codes.insert(code);
    for (const string& code : negative) filter.disabled_codes.insert(code);
  } else if (has_positive && !has_negative) {
    filter = WarningFilter{};
    filter.selection_only = true;
    for (const string& code : positive) filter.selected_codes.insert(code);
  } else {
    // Only-negative (or mixed) specs keep the current baseline. A positive
    // code promotes above the threshold; a negative code always wins.
    for (const string& code : positive) filter.selected_codes.insert(code);
    for (const string& code : negative) filter.disabled_codes.insert(code);
  }
  return true;
}

// --- `nirqoba new` project template -----------------------------------------

static constexpr const char* kProjectManifestTemplate = R"([package]
name = "@NAME@"
version = "0.1.0"

[bin]
name = "@NAME@"
path = "src/main.nrqba"
)";

static constexpr const char* kProjectMainTemplate = R"(// Entry point of the project.
//
// Build: nirqoba build
// Run:   nirqoba run -- <arguments>

import greeting;

int function main(string[] args) {
    greeting.greet(args.length);
    return 0;
}
)";

static constexpr const char* kProjectGreetingTemplate = R"(module greeting;

// Called from main with the number of command-line arguments.
public void function greet(int argument_count) {
    if (argument_count == 0) {
        print("Hello from Nirqoba!");
        return;
    }
    print("Hello from Nirqoba, with arguments!");
}
)";

static bool write_scaffold_file(const fs::path& path, const string& contents,
                                string& error) {
  ofstream out(path, ios::binary | ios::trunc);
  if (!out) {
    error = "cannot create '" + path.string() + "'";
    return false;
  }
  out << contents;
  if (!out) {
    error = "cannot write '" + path.string() + "'";
    return false;
  }
  return true;
}

static int create_project(const string& directory) {
  fs::path root(directory);
  // `nirqoba new myproj/` names the same directory as `myproj`; without this
  // the empty filename makes the package name fall back to "project".
  if (root.filename().empty()) root = root.parent_path();
  error_code ec;

  if (fs::exists(root, ec) && !fs::is_empty(root, ec)) {
    DiagnosticEngine diag;
    diag.error(diag::kProjectScaffoldFailed, SourceLocation{},
               "directory '" + directory + "' already exists and is not empty");
    render_diagnostics(diag, nullptr);
    return 1;
  }

  // Build the whole project in a sibling staging directory and rename it into
  // place. A failed write therefore cannot leave a project with some of its
  // files, and an existing empty target is only removed at the commit point.
  TemporaryDirectory staging(
      TemporaryDirectory::make_staged_path(root), root);
  if (!staging.create()) {
    DiagnosticEngine diag;
    diag.error(diag::kProjectScaffoldFailed, SourceLocation{},
               "cannot create a staging directory beside '" + directory + "'");
    render_diagnostics(diag, nullptr);
    return 1;
  }

  fs::create_directories(staging.staged_path() / "src", ec);
  if (ec) {
    DiagnosticEngine diag;
    diag.error(diag::kProjectScaffoldFailed, SourceLocation{},
               "cannot create project directories in '" + directory + "': " +
                   ec.message());
    render_diagnostics(diag, nullptr);
    return 1;
  }

  const string name = root.filename().empty() ? string("project")
                                              : root.filename().string();
  string manifest = kProjectManifestTemplate;
  constexpr const char* kNamePlaceholder = "@NAME@";
  for (size_t at = manifest.find(kNamePlaceholder); at != string::npos;
       at = manifest.find(kNamePlaceholder))
    manifest.replace(at, string_view(kNamePlaceholder).size(), name);
  string error;
  if (!write_scaffold_file(staging.staged_path() / "Nirqoba.toml", manifest,
                           error) ||
      !write_scaffold_file(staging.staged_path() / "src" / "main.nrqba",
                           kProjectMainTemplate, error) ||
      !write_scaffold_file(staging.staged_path() / "src" / "greeting.nrqba",
                           kProjectGreetingTemplate, error)) {
    DiagnosticEngine diag;
    diag.error(diag::kProjectScaffoldFailed, SourceLocation{}, error);
    render_diagnostics(diag, nullptr);
    return 1;
  }

  string readme = "# " + name + "\n\n"
      "A Nirqoba project.\n\n"
      "## Layout\n\n"
      "- `Nirqoba.toml` - the project manifest: package, entry points and path "
      "dependencies.\n"
      "- `src/main.nrqba` - entry point; `main` receives the command-line "
      "arguments.\n"
      "- `src/greeting.nrqba` - a module imported by the entry point.\n\n"
      "## Build and run\n\n"
      "```text\n"
      "nirqoba build\n"
      "nirqoba run -- one two\n"
      "```\n\n"
      "A path dependency is added to the manifest and imported by name:\n\n"
      "```toml\n"
      "[dependencies]\n"
      "utils = { path = \"../utils\" }\n"
      "```\n";
  if (!write_scaffold_file(staging.staged_path() / "README.md", readme,
                           error)) {
    DiagnosticEngine diag;
    diag.error(diag::kProjectScaffoldFailed, SourceLocation{}, error);
    render_diagnostics(diag, nullptr);
    return 1;
  }

  if (!staging.publish()) {
    DiagnosticEngine diag;
    diag.error(diag::kProjectScaffoldFailed, SourceLocation{},
               "cannot publish project directory '" + directory + "'");
    render_diagnostics(diag, nullptr);
    return 1;
  }

  cout << "created project '" << name << "' in " << directory << "\n"
            << "  Nirqoba.toml\n"
            << "  src/main.nrqba\n"
            << "  src/greeting.nrqba\n"
            << "  README.md\n\n"
            << "next:\n"
            << "  cd " << directory << "\n"
            << "  nirqoba run\n";
  return 0;
}

// Driver-level diagnostics (project loading, option validation, artifact
// publishing) honour the same format selection as pipeline diagnostics.
static DiagnosticRenderOptions cli_render_options(bool json) {
  DiagnosticRenderOptions render_opts;
  render_opts.format =
      json ? DiagnosticFormat::Json : DiagnosticFormat::Human;
  render_opts.color = diagnostic_color_enabled();
  return render_opts;
}

static void render_cli_diagnostics(const DiagnosticEngine& diag, bool json) {
  render_diagnostics(diag, nullptr, cli_render_options(json));
}

// The pipeline options every command starts from: the project graph's search
// space and every compiler configuration flag. Each command adds its own inputs
// and outputs to a copy, so a build and a test run set the same configuration
// without keeping two lists in step.
static PipelineOptions base_pipeline_options(const CommandLineOptions& options) {
  PipelineOptions pipe_opts;
  pipe_opts.source_paths = options.source_paths;
  pipe_opts.module_search_paths = options.module_paths;
  pipe_opts.module_mappings = options.module_mappings;
  pipe_opts.dep_info_path = options.dep_info_path;
  pipe_opts.json_diagnostics = options.json_diagnostics;
  pipe_opts.verbose = options.verbose;
  pipe_opts.optimization_level = options.optimization_level;
  pipe_opts.ipo_mode = options.ipo_mode;
  pipe_opts.pgo_mode = options.pgo_mode;
  pipe_opts.pgo_profile_path = options.pgo_profile_path;
  pipe_opts.pgo_cold_mode = options.pgo_cold_mode;
  pipe_opts.target_profile = options.target_profile;
  pipe_opts.target_triple = options.target_triple;
  pipe_opts.target_cpu = options.target_cpu;
  pipe_opts.target_features = options.target_features;
  pipe_opts.capability_overrides = options.capability_overrides;
  pipe_opts.cfg_symbols = options.cfg_symbols;
  pipe_opts.emit_remarks = options.emit_remarks;
  pipe_opts.remarks_missed_only = options.remarks_missed_only;
  pipe_opts.remark_filter = options.remark_filter;
  pipe_opts.fast_math = options.fast_math;
  pipe_opts.inspect_cdmm = options.inspect_cdmm;
  pipe_opts.warning_filter = options.warning_filter;
  pipe_opts.warning_confirmation = options.warning_confirmation;
  pipe_opts.ignore_warnings = options.ignore_warnings;
  pipe_opts.nve_policy = options.nve_policy;
  pipe_opts.nve_trust_policy = options.nve_trust_policy;
  pipe_opts.capability_runtime = options.capability_runtime;
  pipe_opts.emit_debug_info = options.emit_debug_info;
  pipe_opts.link_libs = options.link_libs;
  pipe_opts.link_search_paths = options.link_search_paths;
  pipe_opts.link_args = options.link_args;
  // The flag is the only place the two configurations differ at the command
  // line; everything downstream is derived from this one value.
  pipe_opts.runtime_configuration = runtime_configuration(options.debug_enabled);
  return pipe_opts;
}

// `nirqoba target` resolves target selection the same way a build does, then
// prints the platform descriptor that `@cfg(...)`, the platform builtins and
// the capability checks see for that configuration. It reads no source file.
static int run_target_command(const CommandLineOptions& options) {
  OptimizationOptions backend_options;
  backend_options.level = options.optimization_level;
  backend_options.ipo = options.ipo_mode;
  backend_options.pgo = options.pgo_mode;
  backend_options.pgo_profile_path = options.pgo_profile_path;
  backend_options.pgo_cold = options.pgo_cold_mode;
  backend_options.target_profile = options.target_profile;
  backend_options.target_triple = options.target_triple;
  backend_options.target_cpu = options.target_cpu;
  backend_options.target_features = options.target_features;

  TargetConfiguration target_config;
  DiagnosticEngine diag;
  if (!resolve_target_configuration(backend_options, target_config, diag)) {
    render_cli_diagnostics(diag, options.json_diagnostics);
    return 2;
  }
  TargetPlatform platform =
      build_target_platform(target_config.triple, host_target_triple());
  if (!apply_capability_overrides(platform, options.capability_overrides,
                                  diag)) {
    render_cli_diagnostics(diag, options.json_diagnostics);
    return 2;
  }
  for (const string& symbol : options.cfg_symbols) {
    string symbol_error;
    if (!parse_cfg_symbol_name(symbol, symbol_error)) {
      diag.error(diag::kInvalidCommandLine, SourceLocation{}, symbol_error);
      render_cli_diagnostics(diag, options.json_diagnostics);
      return 2;
    }
    platform.cfg_symbols.insert(symbol);
  }
  cout << format_target_platform(platform);
  return 0;
}

// `nirqoba test` runs every program under the project's `tests/` tree. A test
// is an ordinary program with `main`: it builds against the project's module
// graph and passes when it exits 0.
static int run_project_tests(const ProjectGraph& project,
                             const CommandLineOptions& options) {
  error_code ec;
  const fs::path tests_root = project.root / "tests";
  if (!fs::is_directory(tests_root, ec)) {
    DiagnosticEngine diag;
    diag.error(diag::kMissingEntryPoint, SourceLocation{},
               "project '" + project.manifest.package_name +
                   "' has no 'tests' directory beside '" +
                   project.manifest.manifest_path().string() + "'");
    render_cli_diagnostics(diag, options.json_diagnostics);
    return 1;
  }

  vector<fs::path> tests;
  vector<fs::path> pending{tests_root};
  while (!pending.empty()) {
    const fs::path directory = pending.back();
    pending.pop_back();
    for (const auto& entry : fs::directory_iterator(directory, ec)) {
      if (entry.is_directory()) {
        pending.push_back(entry.path());
        continue;
      }
      if (entry.path().extension() == ".nrqba") tests.push_back(entry.path());
    }
  }
  sort(tests.begin(), tests.end());
  if (tests.empty()) {
    DiagnosticEngine diag;
    diag.error(diag::kMissingEntryPoint, SourceLocation{},
               "project '" + project.manifest.package_name +
                   "' has no test programs under 'tests'");
    render_cli_diagnostics(diag, options.json_diagnostics);
    return 1;
  }

  const fs::path out_directory(options.out_dir);
  fs::create_directories(out_directory, ec);
  if (ec) {
    DiagnosticEngine diag;
    diag.error(diag::kInvalidCommandLine, SourceLocation{},
               "cannot use output directory '" + out_directory.string() +
                   "': " + ec.message());
    render_cli_diagnostics(diag, options.json_diagnostics);
    return 2;
  }

  int failed = 0;
  for (const fs::path& test : tests) {
    error_code relative_error;
    const string name =
        fs::relative(test, project.root, relative_error).generic_string();

    // Two tests can share a stem (`a/util.nrqba`, `b/util.nrqba`). Naming the
    // artifacts after the relative path keeps them from overwriting each other.
    string artifact = name;
    for (char& c : artifact) {
      if (c == '/' || c == '\\' || c == ':') c = '_';
    }
    if (artifact.size() > 6 &&
        artifact.compare(artifact.size() - 6, 6, ".nrqba") == 0)
      artifact.erase(artifact.size() - 6);

    PipelineOptions pipe_opts = base_pipeline_options(options);
    pipe_opts.source_paths = {test.string()};
#ifdef _WIN32
    pipe_opts.output_path = (out_directory / (artifact + ".exe")).string();
    pipe_opts.obj_path = (out_directory / (artifact + ".obj")).string();
#else
    pipe_opts.output_path = (out_directory / artifact).string();
    pipe_opts.obj_path = (out_directory / (artifact + ".o")).string();
#endif
    pipe_opts.emit = EmitKind::Exe;

    DiagnosticEngine diag;
    const int built = run_pipeline(pipe_opts, diag);
    const ProcessResult run_res =
        built == 0
            ? run_process(pipe_opts.output_path, options.trailing_args)
            : ProcessResult{};
    // A test binary is scratch: remove it and its object whether it built, ran
    // or failed, so `nirqoba test` leaves nothing behind.
    error_code cleanup_error;
    fs::remove(pipe_opts.output_path, cleanup_error);
    fs::remove(pipe_opts.obj_path, cleanup_error);

    if (built != 0) {
      cout << "test " << name << " ... FAILED (build)\n";
      ++failed;
      continue;
    }
    if (!run_res.launched) {
      cout << "test " << name << " ... FAILED (start)\n";
      ++failed;
      continue;
    }
    if (!run_res.output.empty()) cout << run_res.output;
    if (!run_res.error_output.empty()) cerr << run_res.error_output;
    if (run_res.exit_code != 0) {
      cout << "test " << name << " ... FAILED (exit " << run_res.exit_code
           << ")\n";
      ++failed;
      continue;
    }
    cout << "test " << name << " ... ok\n";
  }

  if (failed != 0)
    cout << failed << " of " << tests.size() << " test program(s) failed\n";
  return failed == 0 ? 0 : 1;
}

// Renders one supply-chain diagnostic and returns the generic evidence
// failure exit code. Callers return this value directly.
static int fail_supply_chain(const CommandLineOptions& options,
                             const char* code, const string& message) {
  DiagnosticEngine diag;
  diag.error(code, SourceLocation{}, message);
  render_cli_diagnostics(diag, options.json_diagnostics);
  return 1;
}

// The audit runtime accepts printable ASCII without spaces, quotes or
// backslashes in its metadata fields and hashes `resource` before storing it.
// Digest hex and fixed labels are always safe; sanitize anything path-like.
static string safe_audit_resource(const string& raw) {
  string out;
  out.reserve(raw.size());
  for (const char c : raw) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (u >= 0x21 && u <= 0x7e && c != '"' && c != '\\') {
      out.push_back(c);
    } else {
      out.push_back('_');
    }
  }
  if (out.empty()) out = "none";
  if (out.size() > 128) out.resize(128);
  return out;
}

static bool load_optional_policy(const CommandLineOptions& options,
                                 supplychain::SupplyChainPolicy& policy,
                                 bool& has_policy) {
  has_policy = false;
  if (options.policy_path.empty()) return true;
  string error;
  if (!supplychain::load_policy_document(options.policy_path, policy, error)) {
    fail_supply_chain(options, diag::kSupplyChainPolicyViolation, error);
    return false;
  }
  has_policy = true;
  return true;
}

// Emits one compiler-origin event and applies the audit-delivery rule. A
// configured sink failure always fails the operation; an unconfigured sink
// fails only when the active policy sets require_audit.
static bool emit_audit(const CommandLineOptions& options, bool require_audit,
                       const char* event, const char* outcome,
                       const char* reason, const char* operation,
                       const string& resource, const string& correlation,
                       int64_t detail) {
  const supplychain::AuditOutcome result = supplychain::emit_compiler_event(
      event, outcome, reason, operation, safe_audit_resource(resource),
      correlation, detail);
  string error;
  if (!supplychain::audit_policy_satisfied(result, require_audit, event,
                                           error)) {
    fail_supply_chain(options, diag::kSupplyChainAuditFailed,
                      string(event) + ": " + error);
    return false;
  }
  return true;
}

// Best-effort failure event: the operation is already failing, so a delivery
// problem must not replace the primary diagnostic.
static void emit_failure_audit(const char* event, const char* outcome,
                               const char* reason, const char* operation,
                               const string& resource, int64_t detail) {
  supplychain::emit_compiler_event(event, outcome, reason, operation,
                                   safe_audit_resource(resource),
                                   "nirqoba-verify", detail);
}

static bool build_lockfile_record(const ProjectGraph& project,
                                  supplychain::Lockfile& out,
                                  string& error) {
  string tree;
  if (!supplychain::compute_tree_digest(project.root, tree, error)) {
    return false;
  }
  out = supplychain::Lockfile{};
  out.root_name = project.manifest.package_name;
  out.root_version = project.manifest.version;
  out.root_tree_sha256 = tree;
  for (const auto& dep : project.dependencies) {
    out.dependencies.push_back(
        supplychain::LockedDependency{dep.name, dep.version, dep.tree_sha256});
  }
  return true;
}

// `nirqoba lock` writes the deterministic lockfile for the current project.
static int run_lock_command(const CommandLineOptions& options) {
  supplychain::SupplyChainPolicy policy;
  bool has_policy = false;
  if (!load_optional_policy(options, policy, has_policy)) return 1;
  const bool require_audit = has_policy && policy.require_audit;

  error_code ec;
  const fs::path project_dir = fs::current_path(ec);
  if (ec) {
    return fail_supply_chain(options, diag::kInvalidCommandLine,
                             "cannot determine the current directory: " +
                                 ec.message());
  }
  if (!fs::exists(project_dir / "Nirqoba.toml", ec) || ec) {
    return fail_supply_chain(options, diag::kInvalidCommandLine,
                             "'lock' needs a 'Nirqoba.toml' in the current "
                             "directory");
  }
  ProjectGraph project;
  DiagnosticEngine diag;
  if (!load_project_graph(project_dir, project, diag)) {
    render_cli_diagnostics(diag, options.json_diagnostics);
    return 1;
  }
  supplychain::Lockfile lock;
  string error;
  if (!build_lockfile_record(project, lock, error)) {
    return fail_supply_chain(options, diag::kSupplyChainVerificationFailed,
                             "cannot compute project tree digest: " + error);
  }
  string text;
  if (!lock.to_text(text, error)) {
    return fail_supply_chain(options, diag::kSupplyChainVerificationFailed,
                             "cannot serialize lockfile: " + error);
  }
  const fs::path out_path =
      options.lockfile_path.empty()
          ? project.root / "Nirqoba.lock"
          : fs::path(options.lockfile_path);
  if (!supplychain::write_file_atomic(out_path, text, error)) {
    emit_failure_audit("compiler.artifact_verification_failure", "failure",
                       "lockfile_write_failed", "lock", out_path.filename().string(),
                       0);
    return fail_supply_chain(options, diag::kSupplyChainEvidenceWriteFailed,
                             "cannot write lockfile '" + out_path.string() +
                                 "': " + error);
  }
  supplychain::FileDigest lock_digest;
  supplychain::digest_bytes(text, lock_digest);
  if (!emit_audit(options, require_audit, "compiler.lockfile_verified",
                  "success", "lockfile_written", "lock",
                  lock_digest.sha256, "nirqoba-lock",
                  static_cast<int64_t>(lock.dependencies.size()))) {
    return 1;
  }
  if (options.verbose) {
    cout << "wrote lockfile " << out_path.string() << " (" << lock.dependencies.size()
         << " dependenc" << (lock.dependencies.size() == 1 ? "y" : "ies")
         << ")\n";
  }
  return 0;
}

// `nirqoba sign` signs one payload file with HMAC-SHA256 and writes the
// canonical NIRQOBA-SIGNATURE-V1 envelope. The key is read from a bounded file,
// used only in memory, verified by round-tripping through verify_signature and
// wiped before returning; it never appears in output or diagnostics.
static int run_sign_command(const CommandLineOptions& options) {
  supplychain::SupplyChainPolicy policy;
  bool has_policy = false;
  if (!load_optional_policy(options, policy, has_policy)) return 1;
  const bool require_audit = has_policy && policy.require_audit;
  if (has_policy && !policy.allows_algorithm(supplychain::kHmacSha256V1)) {
    return fail_supply_chain(options, diag::kSupplyChainPolicyViolation,
                             "policy does not allow hmac-sha256-v1 signing");
  }

  string error;
  vector<uint8_t> key;
  if (!supplychain::load_hmac_key_document(options.key_file_path, key, error)) {
    return fail_supply_chain(options, diag::kSupplyChainVerificationFailed,
                             "cannot load signing key: " + error);
  }
  struct KeyWipe {
    vector<uint8_t>& key;
    ~KeyWipe() { fill(key.begin(), key.end(), static_cast<uint8_t>(0)); }
  } key_wipe{key};

  string payload;
  if (!supplychain::read_bounded_file(
          fs::path(options.source_paths[0]),
          supplychain::kMaxProvenanceDocumentBytes, payload, error)) {
    emit_failure_audit("compiler.signature_verification_failure", "failure",
                       "payload_unreadable", "sign", "payload", 0);
    return fail_supply_chain(options, diag::kSupplyChainVerificationFailed,
                             "cannot read signing payload: " + error);
  }
  supplychain::SignatureEnvelope envelope;
  if (!supplychain::sign_hmac_sha256(key, payload, envelope, error)) {
    emit_failure_audit("compiler.signature_verification_failure", "failure",
                       "signing_failed", "sign", "payload",
                       static_cast<int64_t>(payload.size()));
    return fail_supply_chain(options, diag::kSupplyChainVerificationFailed,
                             "cannot sign payload: " + error);
  }

  // The produced envelope must pass the same verification path that `verify`
  // and build-time self-checks use, against a one-key in-memory trust store.
  supplychain::TrustStore self_store;
  supplychain::TrustKey self_key;
  self_key.key_id = supplychain::hmac_key_id(key);
  self_key.algorithm = string(supplychain::kHmacSha256V1);
  self_key.state = "active";
  self_store.keys.push_back(self_key);
  if (!supplychain::verify_signature(envelope, payload, self_store, &key,
                                     error)) {
    emit_failure_audit("compiler.signature_verification_failure", "failure",
                       "signature_self_check_failed", "sign", "payload",
                       static_cast<int64_t>(payload.size()));
    return fail_supply_chain(options, diag::kSupplyChainVerificationFailed,
                             "signature self-check failed: " + error);
  }

  string text;
  if (!envelope.to_text(text, error)) {
    return fail_supply_chain(options, diag::kSupplyChainVerificationFailed,
                             "cannot encode signature envelope: " + error);
  }
  if (!supplychain::write_file_atomic(fs::path(options.output_path), text,
                                      error)) {
    emit_failure_audit("compiler.signature_verification_failure", "failure",
                       "signature_write_failed", "sign", "signature", 0);
    return fail_supply_chain(options, diag::kSupplyChainEvidenceWriteFailed,
                             "cannot write signature '" + options.output_path +
                                 "': " + error);
  }
  if (!emit_audit(options, require_audit, "compiler.signature_verified",
                  "success", "signature_created", "sign",
                  envelope.payload_sha256, "nirqoba-sign",
                  static_cast<int64_t>(payload.size()))) {
    return 1;
  }
  if (options.verbose) {
    cout << "wrote signature " << options.output_path << " ("
         << envelope.key_id << ")\n";
  }
  return 0;
}

// `nirqoba verify` checks one artifact against the evidence named on the
// command line and any additional requirements in --policy. Each requested
// check fails closed; a failed audit decision is never converted to success.
static int run_verify_command(const CommandLineOptions& options) {
  supplychain::SupplyChainPolicy policy;
  bool has_policy = false;
  if (!load_optional_policy(options, policy, has_policy)) return 1;
  const bool require_audit = has_policy && policy.require_audit;

  const fs::path artifact_path(options.source_paths[0]);
  string error;
  supplychain::FileDigest artifact_digest;
  if (!supplychain::digest_file(artifact_path, artifact_digest, error)) {
    emit_failure_audit("compiler.artifact_verification_failure", "failure",
                       "artifact_unreadable", "verify", "artifact", 0);
    return fail_supply_chain(options, diag::kSupplyChainVerificationFailed,
                             "cannot digest artifact '" + artifact_path.string() +
                                 "': " + error);
  }
  const int64_t artifact_size =
      static_cast<int64_t>(artifact_digest.size_bytes);

  if (has_policy) {
    string missing;
    if (policy.require_provenance && options.provenance_path.empty()) {
      missing = "provenance";
    } else if (policy.require_attestation && options.attestation_path.empty()) {
      missing = "attestation";
    } else if (policy.require_signature && options.signature_path.empty()) {
      missing = "signature";
    } else if (policy.rollback_mode == "enforce" &&
               options.rollback_state_path.empty()) {
      missing = "rollback state";
    }
    if (!missing.empty()) {
      emit_failure_audit("compiler.artifact_verification_failure", "denied",
                         "policy_evidence_missing", "verify",
                         artifact_digest.sha256, artifact_size);
      return fail_supply_chain(options, diag::kSupplyChainPolicyViolation,
                               "policy requires " + missing +
                                   " evidence, but no matching option was "
                                   "supplied");
    }
  }

  bool provenance_loaded = false;
  supplychain::BuildProvenance provenance;
  string provenance_raw;
  if (!options.provenance_path.empty()) {
    if (!supplychain::load_provenance_document(options.provenance_path,
                                               provenance, provenance_raw,
                                               error)) {
      emit_failure_audit("compiler.artifact_verification_failure", "failure",
                         "provenance_invalid", "verify",
                         artifact_digest.sha256, artifact_size);
      return fail_supply_chain(options, diag::kSupplyChainVerificationFailed,
                               error);
    }
    provenance_loaded = true;
    if (provenance.artifact_sha256 != artifact_digest.sha256 ||
        provenance.artifact_size != artifact_digest.size_bytes) {
      emit_failure_audit("compiler.artifact_verification_failure", "detected",
                         "artifact_digest_mismatch", "verify",
                         artifact_digest.sha256, artifact_size);
      return fail_supply_chain(
          options, diag::kSupplyChainVerificationFailed,
          "artifact does not match the provenance digest binding");
    }
  }

  if (!options.attestation_path.empty()) {
    supplychain::Attestation attestation;
    string attestation_raw;
    if (!supplychain::load_attestation_document(
            options.attestation_path, attestation, attestation_raw, error)) {
      emit_failure_audit("compiler.artifact_verification_failure", "failure",
                         "attestation_invalid", "verify",
                         artifact_digest.sha256, artifact_size);
      return fail_supply_chain(options, diag::kSupplyChainVerificationFailed,
                               error);
    }
    if (!supplychain::verify_attestation(attestation, provenance_raw,
                                         artifact_digest, error)) {
      emit_failure_audit("compiler.artifact_verification_failure", "detected",
                         "attestation_mismatch", "verify",
                         artifact_digest.sha256, artifact_size);
      return fail_supply_chain(options, diag::kSupplyChainVerificationFailed,
                               "attestation verification failed: " + error);
    }
    if (!emit_audit(options, require_audit, "compiler.attestation_verified",
                    "success", "attestation_valid", "verify",
                    artifact_digest.sha256, "nirqoba-verify", artifact_size)) {
      return 1;
    }
  }

  vector<uint8_t> hmac_key;
  bool key_loaded = false;
  struct KeyWipe {
    vector<uint8_t>& key;
    ~KeyWipe() { fill(key.begin(), key.end(), static_cast<uint8_t>(0)); }
  } key_wipe{hmac_key};
  auto ensure_key = [&]() -> bool {
    if (key_loaded) return true;
    if (!supplychain::load_hmac_key_document(options.key_file_path, hmac_key,
                                             error)) {
      return false;
    }
    key_loaded = true;
    return true;
  };

  if (!options.signature_path.empty()) {
    supplychain::TrustStore store;
    if (!supplychain::load_trust_store_document(options.trust_store_path,
                                                store, error)) {
      emit_failure_audit("compiler.signature_verification_failure", "failure",
                         "trust_store_invalid", "verify",
                         artifact_digest.sha256, artifact_size);
      return fail_supply_chain(options, diag::kSupplyChainVerificationFailed,
                               error);
    }
    supplychain::SignatureEnvelope envelope;
    if (!supplychain::load_signature_document(options.signature_path, envelope,
                                              error)) {
      emit_failure_audit("compiler.signature_verification_failure", "failure",
                         "signature_document_invalid", "verify",
                         artifact_digest.sha256, artifact_size);
      return fail_supply_chain(options, diag::kSupplyChainVerificationFailed,
                               error);
    }
    if (has_policy && !policy.allows_algorithm(envelope.algorithm)) {
      emit_failure_audit("compiler.signature_verification_failure", "denied",
                         "algorithm_not_allowed", "verify",
                         artifact_digest.sha256, artifact_size);
      return fail_supply_chain(options, diag::kSupplyChainPolicyViolation,
                               "signature algorithm '" + envelope.algorithm +
                                   "' is not allowed by policy");
    }
    const vector<uint8_t>* hmac_ptr = nullptr;
    if (envelope.algorithm == supplychain::kHmacSha256V1) {
      if (!ensure_key()) {
        emit_failure_audit("compiler.signature_verification_failure",
                           "failure", "hmac_key_unavailable", "verify",
                           artifact_digest.sha256, artifact_size);
        return fail_supply_chain(
            options, diag::kSupplyChainVerificationFailed,
            "HMAC signature verification requires --key-file <path>: " +
                error);
      }
      hmac_ptr = &hmac_key;
    }
    if (!supplychain::verify_signature(envelope, provenance_raw, store,
                                       hmac_ptr, error)) {
      emit_failure_audit("compiler.signature_verification_failure", "denied",
                         "signature_invalid", "verify",
                         artifact_digest.sha256, artifact_size);
      return fail_supply_chain(options, diag::kSupplyChainVerificationFailed,
                               "signature verification failed: " + error);
    }
    if (!emit_audit(options, require_audit, "compiler.signature_verified",
                    "success", "signature_valid", "verify",
                    artifact_digest.sha256, "nirqoba-verify", artifact_size)) {
      return 1;
    }
  }

  bool lock_requested = false;
  fs::path lock_path;
  error_code ec;
  if (!options.lockfile_path.empty()) {
    lock_requested = true;
    lock_path = fs::path(options.lockfile_path);
  } else {
    const fs::path cwd = fs::current_path(ec);
    if (!ec && fs::exists(cwd / "Nirqoba.toml", ec) &&
        !ec && fs::exists(cwd / "Nirqoba.lock", ec) && !ec) {
      lock_requested = true;
      lock_path = cwd / "Nirqoba.lock";
    }
  }
  const bool lock_required = options.require_lockfile ||
                             (has_policy && policy.require_lockfile);
  if (!lock_requested && lock_required) {
    emit_failure_audit("compiler.lockfile_mismatch", "detected",
                       "lockfile_missing", "verify", artifact_digest.sha256,
                       artifact_size);
    if (has_policy && policy.require_lockfile) {
      return fail_supply_chain(
          options, diag::kSupplyChainPolicyViolation,
          "policy requires a lockfile, but none was found; pass "
          "'--lockfile <path>' or run 'nirqoba lock'");
    }
    return fail_supply_chain(
        options, diag::kSupplyChainLockfileMismatch,
        "'--require-lockfile' was set, but no lockfile was found");
  }
  if (lock_requested) {
    const fs::path cwd = fs::current_path(ec);
    if (ec || !fs::exists(cwd / "Nirqoba.toml", ec) || ec) {
      emit_failure_audit("compiler.lockfile_mismatch", "failure",
                         "project_missing", "verify", artifact_digest.sha256,
                         artifact_size);
      return fail_supply_chain(
          options, diag::kSupplyChainLockfileMismatch,
          "lockfile verification requires a project (Nirqoba.toml) in the "
          "current directory");
    }
    ProjectGraph project;
    DiagnosticEngine project_diag;
    if (!load_project_graph(cwd, project, project_diag)) {
      render_cli_diagnostics(project_diag, options.json_diagnostics);
      emit_failure_audit("compiler.lockfile_mismatch", "failure",
                         "project_invalid", "verify", artifact_digest.sha256,
                         artifact_size);
      return 1;
    }
    supplychain::Lockfile fresh;
    if (!build_lockfile_record(project, fresh, error)) {
      emit_failure_audit("compiler.lockfile_mismatch", "failure",
                         "tree_digest_failed", "verify",
                         artifact_digest.sha256, artifact_size);
      return fail_supply_chain(options, diag::kSupplyChainLockfileMismatch,
                               "cannot compute project tree digest: " + error);
    }
    supplychain::Lockfile recorded;
    if (!supplychain::load_lockfile_document(lock_path, recorded, error)) {
      emit_failure_audit("compiler.lockfile_mismatch", "detected",
                         "lockfile_invalid", "verify",
                         artifact_digest.sha256, artifact_size);
      return fail_supply_chain(options, diag::kSupplyChainLockfileMismatch,
                               error);
    }
    if (!supplychain::lockfiles_match(fresh, recorded, error)) {
      emit_failure_audit("compiler.lockfile_mismatch", "detected",
                         "lockfile_mismatch", "verify",
                         artifact_digest.sha256, artifact_size);
      return fail_supply_chain(options, diag::kSupplyChainLockfileMismatch,
                               "lockfile mismatch: " + error);
    }
    if (!emit_audit(options, require_audit, "compiler.lockfile_verified",
                    "success", "lockfile_match", "verify",
                    artifact_digest.sha256, "nirqoba-verify",
                    static_cast<int64_t>(recorded.dependencies.size()))) {
      return 1;
    }
  }

  if (!options.rollback_state_path.empty()) {
    error_code state_ec;
    const bool state_exists =
        fs::exists(fs::path(options.rollback_state_path), state_ec);
    if (state_ec || !state_exists) {
      emit_failure_audit("compiler.rollback_rejected", "detected",
                         "rollback_state_missing", "verify",
                         artifact_digest.sha256, artifact_size);
      return fail_supply_chain(
          options, diag::kSupplyChainRollbackRejected,
          "rollback state '" + options.rollback_state_path +
              "' cannot be read");
    }
    if (!ensure_key()) {
      emit_failure_audit("compiler.rollback_rejected", "failure",
                         "rollback_key_unavailable", "verify",
                         artifact_digest.sha256, artifact_size);
      return fail_supply_chain(
          options, diag::kSupplyChainRollbackRejected,
          "cannot load rollback verification key: " + error);
    }
    supplychain::RollbackState state;
    if (!supplychain::load_rollback_document(options.rollback_state_path,
                                             state, error) ||
        !supplychain::verify_rollback_state(hmac_key, state, error)) {
      emit_failure_audit("compiler.rollback_rejected", "denied",
                         "rollback_state_invalid", "verify",
                         artifact_digest.sha256, artifact_size);
      return fail_supply_chain(options, diag::kSupplyChainRollbackRejected,
                               "rollback state verification failed: " +
                                   error);
    }
    const string product = options.rollback_product.empty()
                               ? "nirqoba"
                               : options.rollback_product;
    const string version =
        !options.rollback_version.empty()
            ? options.rollback_version
            : (provenance_loaded ? provenance.compiler_version
                                 : string(NIRQOBA_VERSION_LABEL));
    supplychain::RollbackDecision decision =
        supplychain::RollbackDecision::RejectState;
    if (!supplychain::check_rollback(state, product, version,
                                     artifact_digest.sha256, decision,
                                     error)) {
      emit_failure_audit("compiler.rollback_rejected", "denied",
                         "rollback_check_failed", "verify",
                         artifact_digest.sha256, artifact_size);
      return fail_supply_chain(options, diag::kSupplyChainRollbackRejected,
                               "rollback check failed: " + error);
    }
    if (decision != supplychain::RollbackDecision::Allow) {
      if (decision == supplychain::RollbackDecision::RejectDowngrade) {
        emit_failure_audit("compiler.rollback_rejected", "denied",
                           "rollback_downgrade", "verify",
                           artifact_digest.sha256, artifact_size);
        return fail_supply_chain(
            options, diag::kSupplyChainRollbackRejected,
            "candidate version '" + version +
                "' is lower than the recorded version '" + state.version +
                "' for product '" + product + "'");
      }
      if (decision == supplychain::RollbackDecision::RejectReplacement) {
        emit_failure_audit("compiler.rollback_rejected", "denied",
                           "artifact_replacement", "verify",
                           artifact_digest.sha256, artifact_size);
        return fail_supply_chain(
            options, diag::kSupplyChainRollbackRejected,
            "candidate artifact digest differs from the recorded artifact "
            "for version '" +
                state.version + "'");
      }
      emit_failure_audit("compiler.rollback_rejected", "denied",
                         "rollback_state_rejected", "verify",
                         artifact_digest.sha256, artifact_size);
      return fail_supply_chain(options, diag::kSupplyChainRollbackRejected,
                               "candidate was rejected by the rollback state");
    }
  }

  if (!emit_audit(options, require_audit, "compiler.artifact_verified",
                  "success", "verification_passed", "verify",
                  artifact_digest.sha256, "nirqoba-verify", artifact_size)) {
    return 1;
  }
  if (options.verbose) {
    cout << "verified " << artifact_path.string() << "\n";
  }
  return 0;
}

// Parses `--name value` or `--name=value` into `out`. Returns false only on
// a malformed option; `matched` distinguishes a non-matching argument. Paths
// and identifiers are rejected when empty so a missing value never silently
// disables evidence enforcement.
static bool parse_value_option(const string& arg, const char* name, int& idx,
                               int argc, const char* const* argv,
                               bool& matched, string& out,
                               string& error_message) {
  matched = false;
  const string flag = string("--") + name;
  if (arg == flag) {
    matched = true;
    if (idx >= argc) {
      error_message = "missing value after '" + flag + "'";
      return false;
    }
    out = argv[idx++];
  } else if (arg.rfind(flag + "=", 0) == 0) {
    matched = true;
    out = arg.substr(flag.size() + 1);
  } else {
    return true;
  }
  if (out.empty()) {
    error_message = "empty value for '" + flag + "'";
    return false;
  }
  return true;
}

}  // namespace

bool parse_command_line(int argc, const char* const* argv,
                        CommandLineOptions& options,
                        string& error_message) {
  if (argc <= 1) {
    options.command = CommandKind::Help;
    return true;
  }

  int idx = 1;
  string first = argv[idx++];

  if (first == "--version" || first == "-v") {
    options.command = CommandKind::Version;
    return true;
  }
  if (first == "--help" || first == "-h") {
    options.command = CommandKind::Help;
    if (idx < argc) options.help_topic = argv[idx++];
    return true;
  }

  if (first == "version") {
    options.command = CommandKind::Version;
    return true;
  }
  if (first == "help") {
    options.command = CommandKind::Help;
    if (idx < argc) options.help_topic = argv[idx++];
    return true;
  }

  if (first == "new") {
    options.command = CommandKind::New;
    while (idx < argc) {
      string arg = argv[idx++];
      if (arg == "--help" || arg == "-h") {
        options.command = CommandKind::Help;
        options.help_topic = "new";
        return true;
      }
      if (arg.rfind("-", 0) == 0) {
        error_message = "unknown option '" + arg + "' for 'new'";
        return false;
      }
      if (!options.project_dir.empty()) {
        error_message = "'new' takes exactly one project directory";
        return false;
      }
      options.project_dir = move(arg);
    }
    if (options.project_dir.empty()) {
      error_message = "no project directory specified for 'new'";
      return false;
    }
    return true;
  }

  if (first == "build") {
    options.command = CommandKind::Build;
  } else if (first == "run") {
    options.command = CommandKind::Run;
  } else if (first == "check") {
    options.command = CommandKind::Check;
  } else if (first == "test") {
    options.command = CommandKind::Test;
  } else if (first == "target") {
    options.command = CommandKind::Target;
  } else if (first == "lock") {
    options.command = CommandKind::Lock;
  } else if (first == "sign") {
    options.command = CommandKind::Sign;
  } else if (first == "verify") {
    options.command = CommandKind::Verify;
  } else {
    error_message = "unknown command '" + first + "'";
    return false;
  }

  // Parse options and source path for build/run/check
  bool seen_dash_dash = false;
  while (idx < argc) {
    string arg = argv[idx++];
    if (seen_dash_dash) {
      options.trailing_args.push_back(move(arg));
      continue;
    }
    if (arg == "--") {
      seen_dash_dash = true;
      continue;
    }
    if (arg == "--help" || arg == "-h") {
      options.command = CommandKind::Help;
      options.help_topic = first;
      return true;
    }
    if (arg == "--verbose") {
      options.verbose = true;
      continue;
    }
    if (arg.rfind("-O", 0) == 0) {
      OptimizationLevel level = options.optimization_level;
      if (!parse_optimization_level(string_view(arg).substr(2), level)) {
        error_message = "invalid optimization level '" + arg +
                        "'; expected -O0, -O1, -O2, -O3, -Os, or -Oz";
        return false;
      }
      options.optimization_level = level;
      continue;
    }
    if (arg == "--opt-level") {
      if (idx >= argc) {
        error_message = "missing level after '--opt-level'";
        return false;
      }
      OptimizationLevel level = options.optimization_level;
      if (!parse_optimization_level(argv[idx++], level)) {
        error_message = "invalid optimization level; expected 0, 1, 2, 3, s, or z";
        return false;
      }
      options.optimization_level = level;
      continue;
    }
    if (arg.rfind("--opt-level=", 0) == 0) {
      OptimizationLevel level = options.optimization_level;
      if (!parse_optimization_level(string_view(arg).substr(12), level)) {
        error_message = "invalid optimization level '" +
                        arg.substr(12) + "'; expected 0, 1, 2, 3, s, or z";
        return false;
      }
      options.optimization_level = level;
      continue;
    }
    if (arg == "--ipo") {
      if (idx >= argc) {
        error_message = "missing mode after '--ipo'";
        return false;
      }
      if (!parse_ipo_mode(argv[idx++], options.ipo_mode)) {
        error_message = "invalid interprocedural mode; expected standard, "
                        "aggressive, or minimal";
        return false;
      }
      continue;
    }
    if (arg.rfind("--ipo=", 0) == 0) {
      IpoMode mode = options.ipo_mode;
      if (!parse_ipo_mode(string_view(arg).substr(6), mode)) {
        error_message = "invalid interprocedural mode '" + arg.substr(6) +
                        "'; expected standard, aggressive, or minimal";
        return false;
      }
      options.ipo_mode = mode;
      continue;
    }
    if (arg == "--pgo-generate") {
      if (options.pgo_mode != PgoMode::None &&
          options.pgo_mode != PgoMode::Generate) {
        error_message = "conflicting profile-guided optimization options";
        return false;
      }
      options.pgo_mode = PgoMode::Generate;
      continue;
    }
    if (arg == "--pgo-use" || arg.rfind("--pgo-use=", 0) == 0) {
      string profile_path;
      if (arg == "--pgo-use") {
        if (idx >= argc) {
          error_message = "missing profile after '--pgo-use'";
          return false;
        }
        profile_path = argv[idx++];
      } else {
        profile_path = arg.substr(10);
      }
      if (profile_path.empty()) {
        error_message = "empty profile path for '--pgo-use'";
        return false;
      }
      if (options.pgo_mode != PgoMode::None &&
          options.pgo_mode != PgoMode::Use) {
        error_message = "conflicting profile-guided optimization options";
        return false;
      }
      options.pgo_mode = PgoMode::Use;
      options.pgo_profile_path = move(profile_path);
      continue;
    }
    if (arg == "--pgo-sample" || arg.rfind("--pgo-sample=", 0) == 0) {
      string profile_path;
      if (arg == "--pgo-sample") {
        if (idx >= argc) {
          error_message = "missing profile after '--pgo-sample'";
          return false;
        }
        profile_path = argv[idx++];
      } else {
        profile_path = arg.substr(13);
      }
      if (profile_path.empty()) {
        error_message = "empty profile path for '--pgo-sample'";
        return false;
      }
      if (options.pgo_mode != PgoMode::None &&
          options.pgo_mode != PgoMode::Sample) {
        error_message = "conflicting profile-guided optimization options";
        return false;
      }
      options.pgo_mode = PgoMode::Sample;
      options.pgo_profile_path = move(profile_path);
      continue;
    }
    if (arg == "--pgo-cold" || arg.rfind("--pgo-cold=", 0) == 0) {
      string_view mode;
      if (arg == "--pgo-cold") {
        if (idx >= argc) {
          error_message = "missing mode after '--pgo-cold'";
          return false;
        }
        mode = argv[idx++];
      } else {
        mode = string_view(arg).substr(11);
      }
      if (!parse_pgo_cold_mode(mode, options.pgo_cold_mode)) {
        error_message = "invalid cold-function mode '" + string(mode) +
                        "'; expected default, optsize, minsize, or optnone";
        return false;
      }
      continue;
    }
    if (arg == "--native") {
      options.target_profile = TargetProfile::Native;
      options.target_profile_specified = true;
      options.native_profile_requested = true;
      continue;
    }
    if (arg == "--target-profile") {
      if (idx >= argc) {
        error_message = "missing profile after '--target-profile'";
        return false;
      }
      if (!parse_target_profile(argv[idx++], options.target_profile)) {
        error_message = "invalid target profile; expected portable, native, or "
                        "explicit";
        return false;
      }
      options.target_profile_specified = true;
      continue;
    }
    if (arg.rfind("--target-profile=", 0) == 0) {
      const string_view profile = string_view(arg).substr(17);
      if (!parse_target_profile(profile, options.target_profile)) {
        error_message = "invalid target profile '" + string(profile) +
                        "'; expected portable, native, or explicit";
        return false;
      }
      options.target_profile_specified = true;
      continue;
    }
    if (arg == "--target" || arg == "--target-triple") {
      if (idx >= argc) {
        error_message = "missing triple after '" + arg + "'";
        return false;
      }
      options.target_triple = argv[idx++];
      continue;
    }
    if (arg.rfind("--target=", 0) == 0) {
      options.target_triple = arg.substr(9);
      continue;
    }
    if (arg.rfind("--target-triple=", 0) == 0) {
      options.target_triple = arg.substr(16);
      continue;
    }
    if (arg == "--target-cpu") {
      if (idx >= argc) {
        error_message = "missing CPU model after '--target-cpu'";
        return false;
      }
      string cpu = argv[idx++];
      if (cpu == "native") {
        options.target_profile = TargetProfile::Native;
        options.target_profile_specified = true;
        options.native_profile_requested = true;
      } else {
        options.target_cpu = move(cpu);
      }
      continue;
    }
    if (arg.rfind("--target-cpu=", 0) == 0) {
      string cpu = arg.substr(13);
      if (cpu == "native") {
        options.target_profile = TargetProfile::Native;
        options.target_profile_specified = true;
        options.native_profile_requested = true;
      } else {
        options.target_cpu = move(cpu);
      }
      continue;
    }
    if (arg == "--target-features") {
      if (idx >= argc) {
        error_message = "missing feature string after '--target-features'";
        return false;
      }
      options.target_features = argv[idx++];
      continue;
    }
    if (arg.rfind("--target-features=", 0) == 0) {
      options.target_features = arg.substr(18);
      continue;
    }
    if (arg == "--capability" || arg.rfind("--capability=", 0) == 0) {
      string spec;
      if (arg == "--capability") {
        if (idx >= argc) {
          error_message = "missing capability override after '--capability'";
          return false;
        }
        spec = argv[idx++];
      } else {
        spec = arg.substr(13);
      }
      if ((spec == "+" || spec == "-") && idx < argc) {
        spec += argv[idx++];
      }
      string capability_name;
      bool add = false;
      string override_error;
      if (!parse_capability_override(spec, capability_name, add,
                                     override_error)) {
        error_message = override_error;
        return false;
      }
      if (!is_known_capability(capability_name)) {
        error_message = "unknown capability '" + capability_name +
                        "'; known capabilities: " +
                        capability_catalog_text();
        return false;
      }
      options.capability_overrides.push_back(move(spec));
      continue;
    }
    if (arg == "--cfg-symbol" || arg.rfind("--cfg-symbol=", 0) == 0) {
      string symbol;
      if (arg == "--cfg-symbol") {
        if (idx >= argc) {
          error_message = "missing configuration symbol after '--cfg-symbol'";
          return false;
        }
        symbol = argv[idx++];
      } else {
        symbol = arg.substr(13);
      }
      string symbol_error;
      if (!parse_cfg_symbol_name(symbol, symbol_error)) {
        error_message = symbol_error;
        return false;
      }
      options.cfg_symbols.push_back(move(symbol));
      continue;
    }
    if (arg == "--warnings" || arg.rfind("--warnings=", 0) == 0) {
      string spec;
      if (arg == "--warnings") {
        if (idx >= argc) {
          error_message = "missing specification after '--warnings'";
          return false;
        }
        spec = argv[idx++];
      } else {
        spec = arg.substr(11);
      }
      if (!apply_warning_spec(spec, options.warning_filter, error_message))
        return false;
      continue;
    }
    if (arg == "--warning-level" || arg.rfind("--warning-level=", 0) == 0) {
      string level_text;
      if (arg == "--warning-level") {
        if (idx >= argc) {
          error_message = "missing level after '--warning-level'";
          return false;
        }
        level_text = argv[idx++];
      } else {
        level_text = arg.substr(16);
      }
      WarningLevel level = WarningLevel::Low;
      if (!parse_warning_level(level_text, level)) {
        error_message = "invalid warning level '" + level_text +
                        "'; expected low, medium, or high";
        return false;
      }
      set_warning_baseline(options.warning_filter, level, true);
      continue;
    }
    if (arg == "--no-warnings") {
      set_warning_baseline(options.warning_filter, WarningLevel::Low, false);
      continue;
    }
    if (arg == "--ignore-warnings") {
      // Presentation-only flag: it takes no argument, and repeating it in one
      // invocation is idempotent.
      options.ignore_warnings = true;
      continue;
    }
    if (arg == "--warning-confirm" ||
        arg.rfind("--warning-confirm=", 0) == 0) {
      string mode_text;
      if (arg == "--warning-confirm") {
        if (idx >= argc) {
          error_message = "missing mode after '--warning-confirm'";
          return false;
        }
        mode_text = argv[idx++];
      } else {
        mode_text = arg.substr(18);
      }
      if (!parse_warning_confirmation(mode_text,
                                      options.warning_confirmation)) {
        error_message = "invalid warning confirmation mode '" + mode_text +
                        "'; expected auto, always, or never";
        return false;
      }
      continue;
    }
    if (arg == "--nve-policy" || arg.rfind("--nve-policy=", 0) == 0) {
      string policy_text;
      if (arg == "--nve-policy") {
        if (idx >= argc) {
          error_message = "missing mode after '--nve-policy'";
          return false;
        }
        policy_text = argv[idx++];
      } else {
        policy_text = arg.substr(13);
      }
      string policy_error;
      if (!nve::parse_nve_policy_flag(policy_text, options.nve_policy,
                                      policy_error)) {
        error_message = policy_error;
        return false;
      }
      continue;
    }
    if (arg == "--capability-runtime" ||
        arg.rfind("--capability-runtime=", 0) == 0) {
      string mode_text;
      if (arg == "--capability-runtime") {
        if (idx >= argc) {
          error_message = "missing mode after '--capability-runtime'";
          return false;
        }
        mode_text = argv[idx++];
      } else {
        mode_text = arg.substr(21);
      }
      string runtime_error;
      if (!nve::parse_capability_runtime_flag(
              mode_text, options.capability_runtime, runtime_error)) {
        error_message = runtime_error;
        return false;
      }
      continue;
    }
    if (arg == "--nve-strict-trust") {
      options.nve_trust_policy.mode = nve::ffi::TrustPolicyMode::Strict;
      options.nve_trust_policy.source = nve::NvePolicySource::CommandLine;
      continue;
    }
    if (arg == "--nve-trust-policy" ||
        arg.rfind("--nve-trust-policy=", 0) == 0) {
      string mode_text;
      if (arg == "--nve-trust-policy") {
        if (idx >= argc) {
          error_message = "missing mode after '--nve-trust-policy'";
          return false;
        }
        mode_text = argv[idx++];
      } else {
        mode_text = arg.substr(19);
      }
      string trust_error;
      if (!nve::ffi::parse_trust_policy_flag(
              mode_text, options.nve_trust_policy, trust_error)) {
        error_message = trust_error;
        return false;
      }
      continue;
    }
    if (arg == "--nve-trust-min" || arg.rfind("--nve-trust-min=", 0) == 0) {
      string level_text;
      if (arg == "--nve-trust-min") {
        if (idx >= argc) {
          error_message = "missing level after '--nve-trust-min'";
          return false;
        }
        level_text = argv[idx++];
      } else {
        level_text = arg.substr(16);
      }
      string trust_error;
      if (!nve::ffi::parse_trust_min_flag(level_text, options.nve_trust_policy,
                                          trust_error)) {
        error_message = trust_error;
        return false;
      }
      continue;
    }
    if (arg == "--nve-ffi-metadata" ||
        arg.rfind("--nve-ffi-metadata=", 0) == 0) {
      string meta_path;
      if (arg == "--nve-ffi-metadata") {
        if (idx >= argc) {
          error_message = "missing path after '--nve-ffi-metadata'";
          return false;
        }
        meta_path = argv[idx++];
      } else {
        meta_path = arg.substr(19);
      }
      options.nve_trust_policy.metadata_paths.push_back(std::move(meta_path));
      continue;
    }
    if (arg == "--remarks") {
      options.emit_remarks = true;
      continue;
    }
    if (arg == "--fast-math") {
      options.fast_math = true;
      continue;
    }
    if (arg == "--inspect-cdmm") {
      options.inspect_cdmm = true;
      continue;
    }
    if (arg == "--debug") {
      options.emit_debug_info = true;
      continue;
    }
    if (arg == "--debug-enabled") {
      options.debug_enabled = true;
      continue;
    }
    if (arg == "--keep-artifacts") {
      options.keep_artifacts = true;
      continue;
    }
    if (arg.rfind("--remarks=", 0) == 0) {
      string_view mode = string_view(arg).substr(10);
      options.emit_remarks = true;
      if (mode == "all") {
        options.remarks_missed_only = false;
        options.remark_filter.clear();
      } else if (mode == "missed") {
        options.remarks_missed_only = true;
        options.remark_filter.clear();
      } else if (!mode.empty()) {
        // Any other value narrows reporting to passes whose name contains it,
        // which is how `--remarks=loop-vectorize` asks a single question.
        options.remarks_missed_only = false;
        options.remark_filter = string(mode);
      } else {
        error_message = "empty remark mode; expected 'all', 'missed', or a "
                        "pass name";
        return false;
      }
      continue;
    }
    if (arg == "-o") {
      if (idx >= argc) {
        error_message = "missing path after '-o'";
        return false;
      }
      options.output_path = argv[idx++];
      continue;
    }
    if (arg.rfind("-o", 0) == 0 && arg.size() > 2) {
      options.output_path = arg.substr(2);
      continue;
    }
    if (arg == "--out-dir") {
      if (idx >= argc) {
        error_message = "missing directory after '--out-dir'";
        return false;
      }
      options.out_dir = argv[idx++];
      continue;
    }
    if (arg.rfind("--out-dir=", 0) == 0) {
      options.out_dir = arg.substr(10);
      continue;
    }
    if (arg == "--module-path") {
      if (idx >= argc) {
        error_message = "missing directory after '--module-path'";
        return false;
      }
      options.module_paths.push_back(argv[idx++]);
      continue;
    }
    if (arg.rfind("--module-path=", 0) == 0) {
      options.module_paths.push_back(arg.substr(14));
      continue;
    }
    if (arg == "--link-lib") {
      if (idx >= argc) {
        error_message = "missing library name after '--link-lib'";
        return false;
      }
      string lib_name = argv[idx++];
      if (lib_name.empty()) {
        error_message = "empty library name for '--link-lib'";
        return false;
      }
      options.link_libs.push_back(move(lib_name));
      continue;
    }
    if (arg.rfind("--link-lib=", 0) == 0) {
      string lib_name = arg.substr(11);
      if (lib_name.empty()) {
        error_message = "empty library name for '--link-lib'";
        return false;
      }
      options.link_libs.push_back(move(lib_name));
      continue;
    }
    if (arg == "--link-search-path") {
      if (idx >= argc) {
        error_message = "missing directory after '--link-search-path'";
        return false;
      }
      string directory = argv[idx++];
      if (directory.empty()) {
        error_message = "empty directory for '--link-search-path'";
        return false;
      }
      options.link_search_paths.push_back(move(directory));
      continue;
    }
    if (arg.rfind("--link-search-path=", 0) == 0) {
      string directory = arg.substr(19);
      if (directory.empty()) {
        error_message = "empty directory for '--link-search-path'";
        return false;
      }
      options.link_search_paths.push_back(move(directory));
      continue;
    }
    if (arg == "--link-arg") {
      if (idx >= argc) {
        error_message = "missing argument after '--link-arg'";
        return false;
      }
      string extra = argv[idx++];
      if (extra.empty()) {
        error_message = "empty argument for '--link-arg'";
        return false;
      }
      options.link_args.push_back(move(extra));
      continue;
    }
    if (arg.rfind("--link-arg=", 0) == 0) {
      string extra = arg.substr(11);
      if (extra.empty()) {
        error_message = "empty argument for '--link-arg'";
        return false;
      }
      options.link_args.push_back(move(extra));
      continue;
    }
    if (arg.rfind("--emit=", 0) == 0) {
      string_view kind_str = string_view(arg).substr(7);
      if (!parse_emit_kind(kind_str, options.emit)) {
        error_message = "invalid emit kind '" + string(kind_str) +
                        "'; expected ast, layout, tir, mlir, llvm, llvm-raw, or obj";
        return false;
      }
      options.emit_specified = true;
      continue;
    }
    if (arg == "--message-format" || arg.rfind("--message-format=", 0) == 0) {
      string format;
      if (arg == "--message-format") {
        if (idx >= argc) {
          error_message = "missing format after '--message-format'";
          return false;
        }
        format = argv[idx++];
      } else {
        format = arg.substr(17);
      }
      if (format == "human") {
        options.json_diagnostics = false;
      } else if (format == "json") {
        options.json_diagnostics = true;
      } else {
        error_message = "invalid message format '" + format +
                        "'; expected 'human' or 'json'";
        return false;
      }
      continue;
    }
    if (arg == "--dep-info" || arg.rfind("--dep-info=", 0) == 0) {
      string path;
      if (arg == "--dep-info") {
        if (idx >= argc) {
          error_message = "missing path after '--dep-info'";
          return false;
        }
        path = argv[idx++];
      } else {
        path = arg.substr(11);
      }
      if (path.empty()) {
        error_message = "empty path for '--dep-info'";
        return false;
      }
      options.dep_info_path = move(path);
      continue;
    }
    if (arg == "--require-lockfile") {
      options.require_lockfile = true;
      continue;
    }
    {
      const pair<const char*, string*> value_options[] = {
          {"provenance", &options.provenance_path},
          {"attestation", &options.attestation_path},
          {"signature", &options.signature_path},
          {"key-file", &options.key_file_path},
          {"trust-store", &options.trust_store_path},
          {"policy", &options.policy_path},
          {"lockfile", &options.lockfile_path},
          {"rollback-state", &options.rollback_state_path},
          {"product", &options.rollback_product},
          {"version", &options.rollback_version},
      };
      bool handled = false;
      for (const auto& entry : value_options) {
        bool matched = false;
        if (!parse_value_option(arg, entry.first, idx, argc, argv, matched,
                                *entry.second, error_message)) {
          return false;
        }
        if (matched) {
          handled = true;
          break;
        }
      }
      if (handled) continue;
    }
    if (arg.rfind("-", 0) == 0) {
      error_message = "unknown option '" + arg + "'";
      return false;
    }

    // For `nirqoba run`, positional arguments that appear after the script name
    // (and do not name an additional `.nrqba` source file) belong to the
    // executed program, just like arguments after `--`.
    const bool is_nrqba_source =
        arg.size() >= 6 &&
        arg.compare(arg.size() - 6, 6, ".nrqba") == 0;
    if (options.command == CommandKind::Run && !options.source_paths.empty() &&
        !is_nrqba_source) {
      options.trailing_args.push_back(move(arg));
      seen_dash_dash = true;
      continue;
    }

    options.source_paths.push_back(move(arg));
  }

  // Infer the profile when the user did not name one. Any explicit target
  // input means the build is tied to a known deployment target; otherwise the
  // output stays on the portable x86-64 baseline.
  if (!options.target_profile_specified) {
    const bool has_explicit_target =
        !options.target_triple.empty() ||
        (!options.target_cpu.empty() && options.target_cpu != "generic") ||
        !options.target_features.empty();
    options.target_profile = has_explicit_target ? TargetProfile::Explicit
                                                 : TargetProfile::Portable;
  }

  if (options.pgo_mode == PgoMode::Use &&
      options.pgo_profile_path.empty()) {
    error_message = "'--pgo-use' requires a merged profile file";
    return false;
  }
  if (options.pgo_mode == PgoMode::Sample &&
      options.pgo_profile_path.empty()) {
    error_message = "'--pgo-sample' requires a sample profile file";
    return false;
  }

  // A command may run without a source file: the driver builds the project in
  // the current directory when it finds a `Nirqoba.toml`. `test` always does,
  // because it runs the project's own test programs.
  if (options.command == CommandKind::Test && !options.source_paths.empty()) {
    error_message = "'test' runs the current project and takes no source file";
    return false;
  }
  if (options.command == CommandKind::Target && !options.source_paths.empty()) {
    error_message =
        "'target' prints target information and takes no source file";
    return false;
  }

  if (options.command == CommandKind::Check) {
    if (options.emit_specified &&
        options.emit != EmitKind::Ast &&
        options.emit != EmitKind::Tir) {
      error_message = "'check' only supports --emit=ast or --emit=tir";
      return false;
    }
  }

  // S6 supply-chain command and evidence validation. Usage errors fail before
  // any build, lockfile write or evidence check runs.
  const bool has_supply_chain_evidence =
      !options.provenance_path.empty() || !options.attestation_path.empty() ||
      !options.signature_path.empty() || !options.key_file_path.empty() ||
      !options.trust_store_path.empty() || !options.policy_path.empty() ||
      !options.lockfile_path.empty() || options.require_lockfile ||
      !options.rollback_state_path.empty() ||
      !options.rollback_product.empty() || !options.rollback_version.empty();
  if (options.command == CommandKind::Run ||
      options.command == CommandKind::Check ||
      options.command == CommandKind::Test ||
      options.command == CommandKind::Target) {
    if (has_supply_chain_evidence) {
      error_message =
          "supply-chain evidence options are only supported with 'build', "
          "'lock', 'sign' or 'verify'";
      return false;
    }
  }
  if (!options.attestation_path.empty() && options.provenance_path.empty()) {
    error_message = "'--attestation' requires '--provenance'";
    return false;
  }
  if (!options.signature_path.empty() && options.provenance_path.empty()) {
    error_message = "'--signature' requires '--provenance'";
    return false;
  }
  if (options.command == CommandKind::Build && has_supply_chain_evidence &&
      options.emit != EmitKind::Exe && options.emit != EmitKind::Obj) {
    error_message =
        "supply-chain evidence requires a built artifact (exe or obj)";
    return false;
  }
  if (options.command == CommandKind::Lock) {
    if (!options.source_paths.empty()) {
      error_message = "'lock' works on the current project and takes no file";
      return false;
    }
    if (!options.trailing_args.empty()) {
      error_message = "'lock' does not accept arguments after '--'";
      return false;
    }
  }
  if (options.command == CommandKind::Sign) {
    if (options.source_paths.size() != 1) {
      error_message = "'sign' takes exactly one payload file";
      return false;
    }
    if (options.output_path.empty()) {
      error_message = "'sign' requires '-o <signature-path>'";
      return false;
    }
    if (options.key_file_path.empty()) {
      error_message = "'sign' requires '--key-file <path>'";
      return false;
    }
  }
  if (options.command == CommandKind::Verify) {
    if (options.source_paths.size() != 1) {
      error_message = "'verify' takes exactly one artifact file";
      return false;
    }
    if (!options.trailing_args.empty()) {
      error_message = "'verify' does not accept arguments after '--'";
      return false;
    }
    if (!options.signature_path.empty() && options.trust_store_path.empty()) {
      error_message = "'--signature' verification requires '--trust-store'";
      return false;
    }
  }
  if (!options.rollback_state_path.empty() && options.key_file_path.empty()) {
    error_message = "'--rollback-state' requires '--key-file'";
    return false;
  }

  return true;
}

int run_driver(int argc, const char* const* argv) {
  CommandLineOptions options;
  string error_message;
  if (!parse_command_line(argc, argv, options, error_message)) {
    DiagnosticEngine diag;
    diag.error(diag::kInvalidCommandLine, SourceLocation{}, error_message);
    render_cli_diagnostics(diag, options.json_diagnostics);
    return 2;  // Exit code 2: invalid usage
  }

  if (options.command == CommandKind::Version) {
    print_version();
    return 0;
  }

  if (options.command == CommandKind::New) {
    return create_project(options.project_dir);
  }

  if (options.command == CommandKind::Help) {
    if (options.help_topic.empty()) {
      print_general_help();
    } else {
      print_command_help(options.help_topic);
    }
    return 0;
  }

  if (options.command == CommandKind::Target) {
    return run_target_command(options);
  }

  if (options.command == CommandKind::Lock) {
    return run_lock_command(options);
  }

  if (options.command == CommandKind::Sign) {
    return run_sign_command(options);
  }

  if (options.command == CommandKind::Verify) {
    return run_verify_command(options);
  }

  // A project is a directory with a `Nirqoba.toml`. `test` always works on a
  // project, and the other commands fall back to the current directory's
  // project when no source file is named.
  ProjectGraph project;
  bool project_mode = false;
  if (options.command == CommandKind::Test || options.source_paths.empty()) {
    error_code ec;
    const fs::path current_directory = fs::current_path(ec);
    DiagnosticEngine diag;
    if (ec || !fs::exists(current_directory / "Nirqoba.toml")) {
      diag.error(diag::kInvalidCommandLine, SourceLocation{},
                 options.command == CommandKind::Test
                     ? "'test' needs a 'Nirqoba.toml' in the current directory"
                     : "no source file was named and the current directory "
                       "has no 'Nirqoba.toml'");
      render_cli_diagnostics(diag, options.json_diagnostics);
      return 2;
    }
    if (!load_project_graph(current_directory, project, diag)) {
      render_cli_diagnostics(diag, options.json_diagnostics);
      return 1;
    }
    project_mode = true;
    // The root project manifest may select a policy. A command-line flag is
    // recorded as CommandLine and takes precedence; otherwise the manifest
    // value becomes effective.
    if (options.nve_policy.source == nve::NvePolicySource::Default &&
        project.manifest.has_nve_policy) {
      options.nve_policy.mode = project.manifest.nve_policy;
      options.nve_policy.source = nve::NvePolicySource::Manifest;
    }
    if (options.capability_runtime.source ==
            nve::CapabilityRuntimeSource::Default &&
        project.manifest.has_capability_runtime) {
      options.capability_runtime.mode = project.manifest.capability_runtime;
      options.capability_runtime.source =
          nve::CapabilityRuntimeSource::Manifest;
    }
    if (options.nve_trust_policy.source == nve::NvePolicySource::Default &&
        project.manifest.has_nve_trust_policy) {
      options.nve_trust_policy.mode = project.manifest.nve_trust_mode;
      options.nve_trust_policy.source = nve::NvePolicySource::Manifest;
    }
    if (options.nve_trust_policy.min_level_source ==
            nve::NvePolicySource::Default &&
        project.manifest.has_nve_trust_min) {
      options.nve_trust_policy.min_level = project.manifest.nve_trust_min;
      options.nve_trust_policy.min_level_source =
          nve::NvePolicySource::Manifest;
    }
    for (const auto& mp : project.manifest.nve_trust_metadata) {
      options.nve_trust_policy.metadata_paths.push_back(mp);
    }
    for (const auto& dep : project.manifest.dependencies) {
      if (dep.has_trust) {
        options.nve_trust_policy.dependency_overrides.push_back(
            nve::ffi::TrustOverride{dep.name, dep.trust,
                                    nve::NvePolicySource::Manifest, ""});
      }
      if (!dep.metadata_path.empty()) {
        options.nve_trust_policy.metadata_paths.push_back(dep.metadata_path);
      }
    }
    if (options.command != CommandKind::Check &&
        options.command != CommandKind::Test && !project.has_bin) {
      diag.error(diag::kMissingEntryPoint, SourceLocation{},
                 "project '" + project.manifest.package_name +
                     "' has no binary entry point: add '[bin]' or "
                     "'src/main.nrqba'");
      render_cli_diagnostics(diag, options.json_diagnostics);
      return 1;
    }
    // The project's `src/` trees and its named dependency modules are the
    // search space, so the resolver reads the graph the manifest described.
    for (const string& search_path : project.module_search_paths)
      options.module_paths.push_back(search_path);
    for (const ProjectModule& module : project.modules)
      options.module_mappings.push_back(
          ModuleMapping{module.name, module.file.string()});
    for (const string& lib : project.link_libs) {
      if (std::find(options.link_libs.begin(), options.link_libs.end(), lib) ==
          options.link_libs.end()) {
        options.link_libs.push_back(lib);
      }
    }
    for (const string& directory : project.link_search_paths) {
      if (std::find(options.link_search_paths.begin(),
                    options.link_search_paths.end(),
                    directory) == options.link_search_paths.end()) {
        options.link_search_paths.push_back(directory);
      }
    }
    options.link_args.insert(options.link_args.end(),
                             project.link_args.begin(),
                             project.link_args.end());
    if (options.command == CommandKind::Test)
      return run_project_tests(project, options);
    if (options.command == CommandKind::Check && !project.has_bin) {
      // A library-only project is checked through its library entry point. A
      // project with neither section has nothing to check, and pushing an empty
      // path would only produce a confusing "cannot open ''" error.
      if (project.lib_entry.empty()) {
        diag.error(diag::kMissingEntryPoint, SourceLocation{},
                   "project '" + project.manifest.package_name +
                       "' has no entry point: add '[bin]' or '[lib]'");
        render_cli_diagnostics(diag, options.json_diagnostics);
        return 1;
      }
      options.source_paths.push_back(project.lib_entry.string());
    } else {
      options.source_paths.push_back(project.bin_entry.string());
    }
  }

  // A search directory is a real input to the link step. Reject a bad path
  // before compiling instead of letting the linker report it after codegen.
  for (const string& search_path : options.link_search_paths) {
    error_code search_error;
    if (!fs::is_directory(search_path, search_error)) {
      DiagnosticEngine diag;
      diag.error(diag::kInvalidCommandLine, SourceLocation{},
                 "link search path '" + search_path + "' is not a directory");
      render_cli_diagnostics(diag, options.json_diagnostics);
      return 2;
    }
  }

  // Determine artifact paths. A project names its artifact after its package;
  // otherwise the first source file on the command line names it. Imported
  // modules do not produce separate outputs.
  fs::path src_path(options.source_paths.front());
  string stem = project_mode ? project.manifest.package_name
                             : src_path.stem().string();
  fs::path out_directory = fs::path(options.out_dir);
  // `--out-dir` may name a directory that does not exist yet. Creating it
  // before the artifact leases are made keeps a missing directory from
  // surfacing as a staged-output failure partway through a build.
  error_code out_directory_error;
  fs::create_directories(out_directory, out_directory_error);
  if (out_directory_error) {
    DiagnosticEngine diag;
    diag.error(diag::kInvalidCommandLine, SourceLocation{},
               "cannot use output directory '" + out_directory.string() +
                   "': " + out_directory_error.message());
    render_cli_diagnostics(diag, options.json_diagnostics);
    return 2;
  }

  string output_file = options.output_path;
  if (output_file.empty()) {
    if (options.emit == EmitKind::Obj) {
#ifdef _WIN32
      output_file = (out_directory / (stem + ".obj")).string();
#else
      output_file = (out_directory / (stem + ".o")).string();
#endif
    } else {
#ifdef _WIN32
      output_file = (out_directory / (stem + ".exe")).string();
#else
      output_file = (out_directory / stem).string();
#endif
    }
  }

  // `-o sub/app.exe` may name a directory that does not exist yet. Creating it
  // here means the staged artifact lease and the final publish both have a
  // parent, instead of failing partway through the build.
  const fs::path output_parent = fs::path(output_file).parent_path();
  if (!output_parent.empty()) {
    error_code output_parent_error;
    fs::create_directories(output_parent, output_parent_error);
    if (output_parent_error) {
      DiagnosticEngine diag;
      diag.error(diag::kInvalidCommandLine, SourceLocation{},
                 "cannot create output directory '" +
                     output_parent.string() + "': " +
                     output_parent_error.message());
      render_cli_diagnostics(diag, options.json_diagnostics);
      return 2;
    }
  }

  const fs::path object_directory =
      output_parent.empty() ? fs::path(".") : output_parent;
#ifdef _WIN32
  string obj_file = (object_directory / (stem + ".obj")).string();
#else
  string obj_file = (object_directory / (stem + ".o")).string();
#endif

  // `run` owns its executable and object only for the duration of the run.
  // `build` owns them as outputs, but stages each one so a failed compile or
  // link cannot leave a partial artifact at the final path. Both cases use the
  // same move-only lease; only publication differs.
  const EmitKind effective_emit =
      options.command == CommandKind::Run ? EmitKind::Exe : options.emit;
  const bool writes_artifacts =
      (options.command == CommandKind::Run ||
       options.command == CommandKind::Build) &&
      (effective_emit == EmitKind::Exe || effective_emit == EmitKind::Obj);

  optional<TemporaryArtifact> output_lease;
  optional<TemporaryArtifact> object_lease;
  if (writes_artifacts) {
    output_lease.emplace(TemporaryArtifact::make_staged_path(output_file),
                         output_file);
    if (effective_emit == EmitKind::Exe) {
      object_lease.emplace(TemporaryArtifact::make_staged_path(obj_file),
                           obj_file);
    }
  }

  PipelineOptions pipe_opts = base_pipeline_options(options);
  pipe_opts.output_path =
      output_lease ? output_lease->staged_path().string() : output_file;
  pipe_opts.obj_path = object_lease ? object_lease->staged_path().string()
                                    : pipe_opts.output_path;

  if (options.command == CommandKind::Check) {
    // Without an explicit `--emit`, `check` only reports diagnostics: printing
    // the whole TIR module to stdout is not what a silent check asked for.
    pipe_opts.emit =
        options.emit_specified ? options.emit : EmitKind::None;
    DiagnosticEngine diag;
    // For check without emit, run_pipeline up to TIR then stop
    int ret = run_pipeline(pipe_opts, diag);
    return ret;
  }

  if (options.command == CommandKind::Build) {
    pipe_opts.emit = options.emit;
    DiagnosticEngine diag;
    int ret = run_pipeline(pipe_opts, diag);
    if (ret != 0) return ret;

    // Object and executable are published as one failure-atomic set. The
    // transaction keeps the previous finals as hard-link backups and restores
    // both if either replacement fails, so a returned failure cannot leave a
    // new object beside an old executable.
    ArtifactTransaction transaction;
    if (object_lease) transaction.add(std::move(*object_lease));
    if (output_lease) transaction.add(std::move(*output_lease));
    if (!transaction.publish()) {
      diag.error(diag::kArtifactPublishFailed, SourceLocation{},
                 "could not publish build artifacts for '" + output_file +
                     "'");
      render_cli_diagnostics(diag, options.json_diagnostics);
      return 1;
    }
    return 0;
  }

  if (options.command == CommandKind::Run) {
    pipe_opts.emit = EmitKind::Exe;
    DiagnosticEngine diag;
    int ret = run_pipeline(pipe_opts, diag);
    if (ret != 0) return ret;

    // The executable is still owned by its lease while it runs. A crash or a
    // non-zero program exit therefore reaches the same cleanup as success.
    const string executable = pipe_opts.output_path;
    ProcessResult run_res = run_process(executable, options.trailing_args);
    if (!run_res.launched) {
      diag.error(diag::kProgramFailedToStart, SourceLocation{},
                 "failed to execute '" + executable + "': " + run_res.output);
      render_cli_diagnostics(diag, options.json_diagnostics);
      return 1;
    }

    // The program's streams belong to the program's caller: its output goes to
    // this process's standard output and its diagnostics to standard error, so a
    // shell pipeline sees the same split the program produced.
    if (!run_res.output.empty()) {
      cout << run_res.output;
    }
    if (!run_res.error_output.empty()) {
      cerr << run_res.error_output;
    }

    if (options.keep_artifacts) {
      ArtifactTransaction transaction;
      if (object_lease) transaction.add(std::move(*object_lease));
      if (output_lease) transaction.add(std::move(*output_lease));
      if (!transaction.publish()) {
        diag.error(diag::kArtifactPublishFailed, SourceLocation{},
                   "could not keep the generated artifacts");
        render_cli_diagnostics(diag, options.json_diagnostics);
        return 1;
      }
    }
    return run_res.exit_code;
  }

  return 0;
}

}  // namespace nirq
