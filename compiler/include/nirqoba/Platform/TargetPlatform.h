// Platform/TargetPlatform.h — target-aware platform description.
//
// `TargetConfiguration` answers which triple, CPU and features the backend
// emits for. `TargetPlatform` answers what the *program* is allowed to assume
// about the target at compile time: its operating system, architecture, ABI,
// byte order and the capability set it may use in `@cfg(...)` predicates and
// through the platform builtins. The host triple is kept beside it so `@cfg`
// can tell `os("...")` (target) from `host_os("...")` (build machine).
#pragma once

#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace nirq {

class DiagnosticEngine;

enum class TargetOs { Unknown, Windows, Linux, MacOS, FreeBSD, Other };
enum class TargetArch { Unknown, X86_64, AArch64, X86, Arm, RiscV64, Other };
enum class TargetAbi { Unknown, Msvc, Gnu, Musl, Android, MacOS, Other };
enum class TargetEndian { Little, Big };

// Canonical spelling of one enum value (for example "windows", "x86_64",
// "msvc", "little"). Always lower case; never empty.
std::string_view target_os_name(TargetOs os);
std::string_view target_arch_name(TargetArch arch);
std::string_view target_abi_name(TargetAbi abi);
std::string_view target_endian_name(TargetEndian endian);

// Parse a canonical spelling written in `@cfg(...)`. Returns false and leaves
// `out` untouched when the spelling is not one of the catalog's names.
bool parse_target_os_name(std::string_view name, TargetOs& out);
bool parse_target_arch_name(std::string_view name, TargetArch& out);
bool parse_target_abi_name(std::string_view name, TargetAbi& out);
bool parse_target_endian_name(std::string_view name, TargetEndian& out);

// The capability catalog. Capabilities describe what the target platform can
// provide (allocation, filesystem, terminal control, ...) rather than which OS
// it is; `core` is always present. Sorted alphabetically.
const std::vector<std::string>& platform_capability_names();
bool is_known_capability(std::string_view name);
// The catalog joined as "allocator, async, ...", reused in every diagnostic
// that lists known capabilities.
std::string capability_catalog_text();

// A fully resolved target and host description.
struct TargetPlatform {
  // Target
  std::string triple;
  TargetOs os = TargetOs::Unknown;
  TargetArch arch = TargetArch::Unknown;
  TargetAbi abi = TargetAbi::Unknown;
  TargetEndian endian = TargetEndian::Little;
  std::string vendor;
  std::string environment;
  int pointer_bits = 64;

  // Host (the machine running the compiler)
  std::string host_triple;
  TargetOs host_os = TargetOs::Unknown;
  TargetArch host_arch = TargetArch::Unknown;
  TargetAbi host_abi = TargetAbi::Unknown;

  // True when target and host agree on OS, architecture and ABI.
  bool target_is_host = false;
  // True when the target differs from the host; the inverse of target_is_host.
  bool target_is_cross = false;

  // Linking an executable needs the Nirqoba runtime archive, which is built
  // for the host. Cross-target builds stop at the object file instead.
  bool link_supported = false;
  std::string link_support_note;

  // Compile-time capability set for the target. `@cfg(capability("..."))` and
  // `has_capability("...")` read this set; `--capability` overrides only the
  // compile-time answer.
  std::set<std::string> capabilities;

  // Compile-time configuration symbols supplied with `--cfg-symbol=<name>`.
  // They are a separate input from target identity and capabilities, so a
  // build flag such as `--cfg-symbol=use_simd` never changes what OS, arch or
  // ABI is selected. `@cfg(config("name"))` reads this set.
  std::set<std::string> cfg_symbols;

  bool has_capability(std::string_view name) const {
    return capabilities.find(std::string(name)) != capabilities.end();
  }
  bool has_cfg_symbol(std::string_view name) const {
    return cfg_symbols.find(std::string(name)) != cfg_symbols.end();
  }
};

// Builds the platform description for `triple` relative to `host_triple`.
// Never fails: LLVM parses any triple into a best-effort enum mapping, and
// unsupported triples are rejected earlier by `resolve_target_configuration`.
TargetPlatform build_target_platform(const std::string& triple,
                                     const std::string& host_triple);

// Convenience: the platform descriptor for the compiler's default target.
TargetPlatform default_target_platform();

// Applies `--capability` overrides (`+name` adds, `-name` removes) to the
// compile-time capability set. Unknown names or malformed specs are reported
// through NRQ5002 in `diagnostics`; returns false when any override was
// rejected.
bool apply_capability_overrides(TargetPlatform& platform,
                                const std::vector<std::string>& specs,
                                DiagnosticEngine& diagnostics);

// Splits one override spec into its sign and capability name. `add` is true
// for `+name`, false for `-name`. A spec without a leading sign is malformed.
bool parse_capability_override(std::string_view spec, std::string& name,
                               bool& add, std::string& error);

// Validates a `--cfg-symbol` name: a leading letter or underscore followed by
// letters, digits and underscores. Sets `error` and returns false otherwise.
bool parse_cfg_symbol_name(std::string_view name, std::string& error);

// Deterministic multi-line description used by `nirqoba target` and tests.
std::string format_target_platform(const TargetPlatform& platform);

// Compile-time platform builtins. Shared by Sema (which folds them into call
// sites) and the comptime evaluator (which evaluates the same expressions in
// constants and `static_assert`).
bool is_platform_builtin_name(std::string_view name);
// True for `has_capability`, the one platform builtin that takes a string
// literal argument; every other platform builtin takes no arguments.
bool is_platform_builtin_with_argument(std::string_view name);
// Kind of a platform builtin's result.
struct PlatformBuiltinValue {
  enum class Kind { Int, Bool, String };
  Kind kind = Kind::String;
  long long int_value = 0;
  bool bool_value = false;
  std::string string_value;
};
// Computes one platform builtin. `string_argument` is the literal argument
// for `has_capability` and ignored otherwise. Unknown names, unknown
// capability names and wrong arity produce `error`.
bool compute_platform_builtin(std::string_view name,
                              const std::string& string_argument,
                              const TargetPlatform& platform,
                              PlatformBuiltinValue& out, std::string& error);

}  // namespace nirq
