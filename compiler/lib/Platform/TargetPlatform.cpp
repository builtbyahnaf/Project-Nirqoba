#include "nirqoba/Platform/TargetPlatform.h"

#include <sstream>

#include "llvm/ADT/StringRef.h"
#include "llvm/TargetParser/Triple.h"

#include "nirqoba/Backend/TargetInfo.h"
#include "nirqoba/Diagnostics/Diagnostic.h"
#include "nirqoba/Diagnostics/DiagnosticEngine.h"

namespace nirq {
using namespace std;

namespace {

// Capabilities both Windows and Linux targets implement in the runtime and the
// portable standard library. Kept explicit so adding a target makes the
// capability decision visible instead of inheriting another OS's answers.
const std::vector<std::string>& shared_hosted_capabilities() {
  static const std::vector<std::string> capabilities = {
      "allocator",  "async",    "console",  "core",     "environment",
      "ffi",        "filesystem", "memory", "network", "process",
      "threading",  "time",     "tls",
  };
  return capabilities;
}

TargetOs map_os(const llvm::Triple& triple) {
  if (triple.isOSWindows()) return TargetOs::Windows;
  if (triple.isOSLinux()) return TargetOs::Linux;
  if (triple.isMacOSX()) return TargetOs::MacOS;
  if (triple.isOSFreeBSD()) return TargetOs::FreeBSD;
  if (triple.isOSUnknown()) return TargetOs::Unknown;
  return TargetOs::Other;
}

TargetArch map_arch(const llvm::Triple& triple) {
  switch (triple.getArch()) {
    case llvm::Triple::x86_64:
      return TargetArch::X86_64;
    case llvm::Triple::aarch64:
    case llvm::Triple::aarch64_be:
      return TargetArch::AArch64;
    case llvm::Triple::x86:
      return TargetArch::X86;
    case llvm::Triple::arm:
    case llvm::Triple::armeb:
    case llvm::Triple::thumb:
    case llvm::Triple::thumbeb:
      return TargetArch::Arm;
    case llvm::Triple::riscv64:
      return TargetArch::RiscV64;
    case llvm::Triple::UnknownArch:
      return TargetArch::Unknown;
    default:
      return TargetArch::Other;
  }
}

TargetAbi map_abi(const llvm::Triple& triple) {
  if (triple.isKnownWindowsMSVCEnvironment() ||
      (triple.isOSWindows() &&
       triple.getEnvironment() == llvm::Triple::UnknownEnvironment))
    return TargetAbi::Msvc;
  if (triple.isAndroid()) return TargetAbi::Android;
  if (triple.isMusl()) return TargetAbi::Musl;
  if (triple.isGNUEnvironment()) return TargetAbi::Gnu;
  if (triple.isMacOSX()) return TargetAbi::MacOS;
  if (triple.getEnvironment() == llvm::Triple::UnknownEnvironment)
    return TargetAbi::Unknown;
  return TargetAbi::Other;
}

void fill_capabilities(TargetPlatform& platform) {
  platform.capabilities.clear();
  platform.capabilities.insert("core");
  if (platform.os == TargetOs::Windows || platform.os == TargetOs::Linux) {
    for (const std::string& capability : shared_hosted_capabilities())
      platform.capabilities.insert(capability);
  }
  // The terminal module drives the Windows Console API only. Linux keeps its
  // POSIX stdio path and does not claim terminal capability until its own
  // console implementation and validation exist.
  if (platform.os == TargetOs::Windows)
    platform.capabilities.insert("terminal");
}

}  // namespace

string_view target_os_name(TargetOs os) {
  switch (os) {
    case TargetOs::Unknown: return "unknown";
    case TargetOs::Windows: return "windows";
    case TargetOs::Linux: return "linux";
    case TargetOs::MacOS: return "macos";
    case TargetOs::FreeBSD: return "freebsd";
    case TargetOs::Other: return "other";
  }
  return "unknown";
}

string_view target_arch_name(TargetArch arch) {
  switch (arch) {
    case TargetArch::Unknown: return "unknown";
    case TargetArch::X86_64: return "x86_64";
    case TargetArch::AArch64: return "aarch64";
    case TargetArch::X86: return "x86";
    case TargetArch::Arm: return "arm";
    case TargetArch::RiscV64: return "riscv64";
    case TargetArch::Other: return "other";
  }
  return "unknown";
}

string_view target_abi_name(TargetAbi abi) {
  switch (abi) {
    case TargetAbi::Unknown: return "unknown";
    case TargetAbi::Msvc: return "msvc";
    case TargetAbi::Gnu: return "gnu";
    case TargetAbi::Musl: return "musl";
    case TargetAbi::Android: return "android";
    case TargetAbi::MacOS: return "macos";
    case TargetAbi::Other: return "other";
  }
  return "unknown";
}

string_view target_endian_name(TargetEndian endian) {
  switch (endian) {
    case TargetEndian::Little: return "little";
    case TargetEndian::Big: return "big";
  }
  return "little";
}

bool parse_target_os_name(string_view name, TargetOs& out) {
  for (const TargetOs os : {TargetOs::Unknown, TargetOs::Windows,
                            TargetOs::Linux, TargetOs::MacOS,
                            TargetOs::FreeBSD, TargetOs::Other}) {
    if (name == target_os_name(os)) {
      out = os;
      return true;
    }
  }
  return false;
}

bool parse_target_arch_name(string_view name, TargetArch& out) {
  for (const TargetArch arch :
       {TargetArch::Unknown, TargetArch::X86_64, TargetArch::AArch64,
        TargetArch::X86, TargetArch::Arm, TargetArch::RiscV64,
        TargetArch::Other}) {
    if (name == target_arch_name(arch)) {
      out = arch;
      return true;
    }
  }
  return false;
}

bool parse_target_abi_name(string_view name, TargetAbi& out) {
  for (const TargetAbi abi :
       {TargetAbi::Unknown, TargetAbi::Msvc, TargetAbi::Gnu,
        TargetAbi::Musl, TargetAbi::Android, TargetAbi::MacOS,
        TargetAbi::Other}) {
    if (name == target_abi_name(abi)) {
      out = abi;
      return true;
    }
  }
  return false;
}

bool parse_target_endian_name(string_view name, TargetEndian& out) {
  for (const TargetEndian endian : {TargetEndian::Little, TargetEndian::Big}) {
    if (name == target_endian_name(endian)) {
      out = endian;
      return true;
    }
  }
  return false;
}

const vector<string>& platform_capability_names() {
  static const vector<string> names = {
      "allocator", "async",   "console",    "core",     "environment",
      "ffi",       "filesystem", "memory",  "network",  "process",
      "terminal",  "threading",  "time",    "tls",
  };
  return names;
}

bool is_known_capability(string_view name) {
  for (const string& known : platform_capability_names()) {
    if (name == known) return true;
  }
  return false;
}

string capability_catalog_text() {
  string text;
  const vector<string>& catalog = platform_capability_names();
  for (size_t i = 0; i < catalog.size(); ++i) {
    if (i != 0) text += ", ";
    text += catalog[i];
  }
  return text;
}

TargetPlatform build_target_platform(const string& triple,
                                     const string& host_triple) {
  const llvm::Triple target(triple);
  const llvm::Triple host(host_triple);

  TargetPlatform platform;
  platform.triple = triple;
  platform.os = map_os(target);
  platform.arch = map_arch(target);
  platform.abi = map_abi(target);
  platform.endian = target.isLittleEndian() ? TargetEndian::Little
                                            : TargetEndian::Big;
  platform.vendor = target.getVendorName().str();
  platform.environment = target.getEnvironmentName().str();
  platform.pointer_bits = target.isArch64Bit() ? 64 : 32;

  platform.host_triple = host_triple;
  platform.host_os = map_os(host);
  platform.host_arch = map_arch(host);
  platform.host_abi = map_abi(host);

  platform.target_is_host =
      platform.os == platform.host_os && platform.arch == platform.host_arch &&
      platform.abi == platform.host_abi;
  platform.target_is_cross = !platform.target_is_host;
  platform.link_supported = platform.target_is_host;
  platform.link_support_note =
      platform.link_supported
          ? "the target matches the host; the host runtime archive links "
            "this executable"
          : "cross-target linking is not supported: the Nirqoba runtime "
            "archive is built for the host; use --emit=obj for cross-target "
            "compilation";

  fill_capabilities(platform);
  return platform;
}

TargetPlatform default_target_platform() {
  return build_target_platform(default_target_triple(), host_target_triple());
}

bool parse_capability_override(string_view spec, string& name, bool& add,
                               string& error) {
  if (spec.empty()) {
    error = "empty capability override; expected '+name' or '-name'";
    return false;
  }
  const char sign = spec.front();
  if (sign != '+' && sign != '-') {
    error = "malformed capability override '" + string(spec) +
            "'; expected '+name' or '-name'";
    return false;
  }
  name = string(spec.substr(1));
  if (name.empty()) {
    error = "malformed capability override '" + string(spec) +
            "'; expected a capability name after the sign";
    return false;
  }
  add = sign == '+';
  return true;
}

bool apply_capability_overrides(TargetPlatform& platform,
                                const vector<string>& specs,
                                DiagnosticEngine& diagnostics) {
  bool ok = true;
  for (const string& spec : specs) {
    string name;
    bool add = true;
    string error;
    if (!parse_capability_override(spec, name, add, error) ||
        !is_known_capability(name)) {
      if (error.empty()) {
        error = "unknown capability '" + name + "'; known capabilities: " +
                capability_catalog_text();
      }
      diagnostics.error(diag::kInvalidCommandLine, SourceLocation{},
                        error);
      ok = false;
      continue;
    }
    if (add) {
      platform.capabilities.insert(name);
    } else {
      platform.capabilities.erase(name);
    }
  }
  return ok;
}

bool parse_cfg_symbol_name(string_view name, string& error) {
  if (name.empty()) {
    error = "empty configuration symbol; expected a name like 'use_simd'";
    return false;
  }
  for (size_t index = 0; index < name.size(); ++index) {
    const char ch = name[index];
    const bool letter = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
    const bool digit = ch >= '0' && ch <= '9';
    if (letter || ch == '_' || (index > 0 && digit)) continue;
    error = "invalid configuration symbol '" + string(name) +
            "'; expected a name starting with a letter or '_' followed by "
            "letters, digits or '_'";
    return false;
  }
  return true;
}

string format_target_platform(const TargetPlatform& platform) {
  ostringstream out;
  out << "target: " << platform.triple << "\n"
      << "host: " << platform.host_triple << "\n"
      << "os: " << target_os_name(platform.os) << "\n"
      << "arch: " << target_arch_name(platform.arch) << "\n"
      << "abi: " << target_abi_name(platform.abi) << "\n"
      << "endian: " << target_endian_name(platform.endian) << "\n"
      << "pointer-bits: " << platform.pointer_bits << "\n"
      << "vendor: " << platform.vendor << "\n"
      << "environment: " << platform.environment << "\n"
      << "target-is-host: " << (platform.target_is_host ? "yes" : "no")
      << "\n"
      << "cross-compiling: " << (platform.target_is_cross ? "yes" : "no")
      << "\n"
      << "executable-linking: "
      << (platform.link_supported ? "supported" : "unsupported") << "\n"
      << "link-note: " << platform.link_support_note << "\n"
      << "capabilities: ";
  bool first = true;
  for (const string& capability : platform.capabilities) {
    if (!first) out << ", ";
    out << capability;
    first = false;
  }
  out << "\n";
  if (!platform.cfg_symbols.empty()) {
    out << "cfg-symbols: ";
    bool first_symbol = true;
    for (const string& symbol : platform.cfg_symbols) {
      if (!first_symbol) out << ", ";
      out << symbol;
      first_symbol = false;
    }
    out << "\n";
  }
  return out.str();
}

bool is_platform_builtin_name(string_view name) {
  return name == "target_os" || name == "target_arch" ||
         name == "target_abi" || name == "target_triple" ||
         name == "target_vendor" || name == "target_environment" ||
         name == "target_endian" || name == "target_pointer_bits" ||
         name == "target_is_host" || name == "target_is_cross" ||
         name == "host_os" || name == "host_arch" ||
         name == "host_triple" || name == "has_capability";
}

bool is_platform_builtin_with_argument(string_view name) {
  return name == "has_capability";
}

bool compute_platform_builtin(string_view name,
                              const string& string_argument,
                              const TargetPlatform& platform,
                              PlatformBuiltinValue& out, string& error) {
  if (is_platform_builtin_with_argument(name)) {
    if (!is_known_capability(string_argument)) {
      error = "unknown capability '" + string_argument +
              "'; known capabilities: " + capability_catalog_text();
      return false;
    }
    out = PlatformBuiltinValue{};
    out.kind = PlatformBuiltinValue::Kind::Bool;
    out.bool_value = platform.has_capability(string_argument);
    return true;
  }

  if (!is_platform_builtin_name(name)) {
    error = "unknown compile-time platform builtin '" + string(name) + "'";
    return false;
  }

  out = PlatformBuiltinValue{};
  if (name == "target_pointer_bits") {
    out.kind = PlatformBuiltinValue::Kind::Int;
    out.int_value = platform.pointer_bits;
    return true;
  }
  if (name == "target_is_host" || name == "target_is_cross") {
    out.kind = PlatformBuiltinValue::Kind::Bool;
    out.bool_value =
        name == "target_is_host" ? platform.target_is_host
                                 : platform.target_is_cross;
    return true;
  }

  out.kind = PlatformBuiltinValue::Kind::String;
  if (name == "target_os") out.string_value = string(target_os_name(platform.os));
  else if (name == "target_arch") out.string_value = string(target_arch_name(platform.arch));
  else if (name == "target_abi") out.string_value = string(target_abi_name(platform.abi));
  else if (name == "target_triple") out.string_value = platform.triple;
  else if (name == "target_vendor") out.string_value = platform.vendor;
  else if (name == "target_environment") out.string_value = platform.environment;
  else if (name == "target_endian") out.string_value = string(target_endian_name(platform.endian));
  else if (name == "host_os") out.string_value = string(target_os_name(platform.host_os));
  else if (name == "host_arch") out.string_value = string(target_arch_name(platform.host_arch));
  else if (name == "host_triple") out.string_value = platform.host_triple;
  return true;
}

}  // namespace nirq
