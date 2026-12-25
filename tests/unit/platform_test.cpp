#include "test_harness.h"

#include <algorithm>

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Platform/TargetPlatform.h"

using namespace nirq;
using namespace std;

namespace {

bool has_message_containing(const DiagnosticEngine& diagnostics,
                            string_view needle) {
  for (const Diagnostic& diagnostic : diagnostics.diagnostics()) {
    if (diagnostic.message.find(needle) != string::npos) return true;
  }
  return false;
}

}  // namespace

TEST(PlatformTest, NamesRoundTrip) {
  for (const TargetOs os : {TargetOs::Unknown, TargetOs::Windows,
                            TargetOs::Linux, TargetOs::MacOS,
                            TargetOs::FreeBSD, TargetOs::Other}) {
    TargetOs parsed = TargetOs::Unknown;
    ASSERT_TRUE(parse_target_os_name(target_os_name(os), parsed));
    ASSERT_EQ(parsed, os);
  }
  for (const TargetArch arch :
       {TargetArch::Unknown, TargetArch::X86_64, TargetArch::AArch64,
        TargetArch::X86, TargetArch::Arm, TargetArch::RiscV64,
        TargetArch::Other}) {
    TargetArch parsed = TargetArch::Unknown;
    ASSERT_TRUE(parse_target_arch_name(target_arch_name(arch), parsed));
    ASSERT_EQ(parsed, arch);
  }
  for (const TargetAbi abi :
       {TargetAbi::Unknown, TargetAbi::Msvc, TargetAbi::Gnu,
        TargetAbi::Musl, TargetAbi::Android, TargetAbi::MacOS,
        TargetAbi::Other}) {
    TargetAbi parsed = TargetAbi::Unknown;
    ASSERT_TRUE(parse_target_abi_name(target_abi_name(abi), parsed));
    ASSERT_EQ(parsed, abi);
  }
  for (const TargetEndian endian : {TargetEndian::Little, TargetEndian::Big}) {
    TargetEndian parsed = TargetEndian::Little;
    ASSERT_TRUE(parse_target_endian_name(target_endian_name(endian), parsed));
    ASSERT_EQ(parsed, endian);
  }
  TargetOs os = TargetOs::Windows;
  ASSERT_FALSE(parse_target_os_name("plan9", os));
  ASSERT_EQ(os, TargetOs::Windows);
}

TEST(PlatformTest, WindowsMsvcTripleMapping) {
  const TargetPlatform platform =
      build_target_platform("x86_64-pc-windows-msvc", "x86_64-pc-windows-msvc");
  ASSERT_EQ(platform.os, TargetOs::Windows);
  ASSERT_EQ(platform.arch, TargetArch::X86_64);
  ASSERT_EQ(platform.abi, TargetAbi::Msvc);
  ASSERT_EQ(platform.endian, TargetEndian::Little);
  ASSERT_EQ(platform.pointer_bits, 64);
  ASSERT_EQ(platform.vendor, "pc");
  ASSERT_EQ(platform.environment, "msvc");
  ASSERT_TRUE(platform.target_is_host);
  ASSERT_FALSE(platform.target_is_cross);
  ASSERT_TRUE(platform.link_supported);
  ASSERT_TRUE(platform.has_capability("core"));
  ASSERT_TRUE(platform.has_capability("terminal"));
  ASSERT_TRUE(platform.has_capability("filesystem"));
}

TEST(PlatformTest, LinuxTargetOnWindowsHostIsCross) {
  const TargetPlatform platform = build_target_platform(
      "x86_64-unknown-linux-gnu", "x86_64-pc-windows-msvc");
  ASSERT_EQ(platform.os, TargetOs::Linux);
  ASSERT_EQ(platform.arch, TargetArch::X86_64);
  ASSERT_EQ(platform.abi, TargetAbi::Gnu);
  ASSERT_EQ(platform.pointer_bits, 64);
  ASSERT_FALSE(platform.target_is_host);
  ASSERT_TRUE(platform.target_is_cross);
  ASSERT_FALSE(platform.link_supported);
  ASSERT_TRUE(platform.link_support_note.find("--emit=obj") != string::npos);
  ASSERT_EQ(platform.host_os, TargetOs::Windows);
  ASSERT_EQ(platform.host_arch, TargetArch::X86_64);
  ASSERT_TRUE(platform.has_capability("filesystem"));
  ASSERT_FALSE(platform.has_capability("terminal"));
}

TEST(PlatformTest, UnknownTargetKeepsOnlyCoreCapability) {
  const TargetPlatform platform =
      build_target_platform("wasm32-unknown-unknown", "x86_64-pc-windows-msvc");
  ASSERT_EQ(platform.os, TargetOs::Unknown);
  ASSERT_EQ(platform.pointer_bits, 32);
  ASSERT_TRUE(platform.has_capability("core"));
  ASSERT_FALSE(platform.has_capability("filesystem"));
  ASSERT_FALSE(platform.has_capability("terminal"));
}

TEST(PlatformTest, CapabilityCatalogIsSortedAndComplete) {
  const vector<string>& names = platform_capability_names();
  ASSERT_TRUE(is_sorted(names.begin(), names.end()));
  ASSERT_TRUE(is_known_capability("core"));
  ASSERT_TRUE(is_known_capability("terminal"));
  ASSERT_FALSE(is_known_capability("gui"));
  for (const string& name : names)
    ASSERT_TRUE(is_known_capability(name));

  // The diagnostic helper lists the same catalog in the same order.
  string expected;
  for (size_t i = 0; i < names.size(); ++i) {
    if (i != 0) expected += ", ";
    expected += names[i];
  }
  ASSERT_EQ(capability_catalog_text(), expected);
  ASSERT_TRUE(capability_catalog_text().find("core, environment") !=
              string::npos);
  ASSERT_TRUE(capability_catalog_text().find("terminal, threading") !=
              string::npos);
}

TEST(PlatformTest, CapabilityOverridesAddAndRemove) {
  TargetPlatform platform =
      build_target_platform("x86_64-pc-windows-msvc", "x86_64-pc-windows-msvc");
  DiagnosticEngine diagnostics;
  ASSERT_FALSE(apply_capability_overrides(platform, {"-terminal", "+custom"},
                                          diagnostics));
  // `custom` is not in the catalog, so the whole call is rejected while the
  // valid removal still applies.
  ASSERT_TRUE(diagnostics.has_errors());
  ASSERT_TRUE(has_message_containing(diagnostics, "unknown capability 'custom'"));
  ASSERT_FALSE(platform.has_capability("terminal"));

  DiagnosticEngine valid_diagnostics;
  ASSERT_TRUE(apply_capability_overrides(platform, {"+terminal"},
                                         valid_diagnostics));
  ASSERT_FALSE(valid_diagnostics.has_errors());
  ASSERT_TRUE(platform.has_capability("terminal"));
}

TEST(PlatformTest, CapabilityOverrideSyntaxIsChecked) {
  string name;
  bool add = false;
  string error;
  ASSERT_TRUE(parse_capability_override("+terminal", name, add, error));
  ASSERT_EQ(name, string("terminal"));
  ASSERT_TRUE(add);
  ASSERT_TRUE(parse_capability_override("-network", name, add, error));
  ASSERT_EQ(name, string("network"));
  ASSERT_FALSE(add);
  ASSERT_FALSE(parse_capability_override("terminal", name, add, error));
  ASSERT_TRUE(error.find("expected '+name' or '-name'") != string::npos);
  ASSERT_FALSE(parse_capability_override("+", name, add, error));
}

TEST(PlatformTest, FormatIncludesTargetHostSeparation) {
  const TargetPlatform platform = build_target_platform(
      "x86_64-unknown-linux-gnu", "x86_64-pc-windows-msvc");
  const string text = format_target_platform(platform);
  ASSERT_TRUE(text.find("target: x86_64-unknown-linux-gnu\n") != string::npos);
  ASSERT_TRUE(text.find("host: x86_64-pc-windows-msvc\n") != string::npos);
  ASSERT_TRUE(text.find("os: linux\n") != string::npos);
  ASSERT_TRUE(text.find("arch: x86_64\n") != string::npos);
  ASSERT_TRUE(text.find("abi: gnu\n") != string::npos);
  ASSERT_TRUE(text.find("endian: little\n") != string::npos);
  ASSERT_TRUE(text.find("pointer-bits: 64\n") != string::npos);
  ASSERT_TRUE(text.find("target-is-host: no\n") != string::npos);
  ASSERT_TRUE(text.find("cross-compiling: yes\n") != string::npos);
  ASSERT_TRUE(text.find("executable-linking: unsupported\n") != string::npos);
  ASSERT_TRUE(text.find("capabilities: allocator, async, console, core, "
                        "environment, ffi, filesystem, memory, network, "
                        "process, threading, time, tls\n") != string::npos);
}

TEST(PlatformTest, PlatformBuiltinsComputeTargetAndHostValues) {
  const TargetPlatform platform = build_target_platform(
      "x86_64-unknown-linux-gnu", "x86_64-pc-windows-msvc");
  PlatformBuiltinValue value;
  string error;

  ASSERT_TRUE(compute_platform_builtin("target_os", "", platform, value, error));
  ASSERT_EQ(value.kind, PlatformBuiltinValue::Kind::String);
  ASSERT_EQ(value.string_value, string("linux"));

  ASSERT_TRUE(compute_platform_builtin("host_os", "", platform, value, error));
  ASSERT_EQ(value.string_value, string("windows"));

  ASSERT_TRUE(compute_platform_builtin("target_arch", "", platform, value, error));
  ASSERT_EQ(value.string_value, string("x86_64"));

  ASSERT_TRUE(compute_platform_builtin("target_abi", "", platform, value, error));
  ASSERT_EQ(value.string_value, string("gnu"));

  ASSERT_TRUE(
      compute_platform_builtin("target_triple", "", platform, value, error));
  ASSERT_EQ(value.string_value, string("x86_64-unknown-linux-gnu"));

  ASSERT_TRUE(
      compute_platform_builtin("target_endian", "", platform, value, error));
  ASSERT_EQ(value.string_value, string("little"));

  ASSERT_TRUE(
      compute_platform_builtin("target_pointer_bits", "", platform, value, error));
  ASSERT_EQ(value.kind, PlatformBuiltinValue::Kind::Int);
  ASSERT_EQ(value.int_value, 64);

  ASSERT_TRUE(
      compute_platform_builtin("target_is_cross", "", platform, value, error));
  ASSERT_EQ(value.kind, PlatformBuiltinValue::Kind::Bool);
  ASSERT_TRUE(value.bool_value);

  ASSERT_TRUE(
      compute_platform_builtin("target_is_host", "", platform, value, error));
  ASSERT_FALSE(value.bool_value);

  ASSERT_TRUE(
      compute_platform_builtin("has_capability", "filesystem", platform,
                               value, error));
  ASSERT_EQ(value.kind, PlatformBuiltinValue::Kind::Bool);
  ASSERT_TRUE(value.bool_value);

  ASSERT_TRUE(
      compute_platform_builtin("has_capability", "terminal", platform,
                               value, error));
  ASSERT_FALSE(value.bool_value);

  ASSERT_FALSE(
      compute_platform_builtin("has_capability", "gui", platform, value, error));
  ASSERT_TRUE(error.find("unknown capability 'gui'") != string::npos);
  ASSERT_FALSE(compute_platform_builtin("target_bogus", "", platform, value,
                                        error));
}

TEST(PlatformTest, DefaultPlatformMatchesHost) {
  const TargetPlatform platform = default_target_platform();
  ASSERT_EQ(platform.triple, platform.host_triple);
  ASSERT_TRUE(platform.target_is_host);
  ASSERT_TRUE(platform.link_supported);
  ASSERT_EQ(platform.os, TargetOs::Windows);
  ASSERT_TRUE(is_platform_builtin_name("has_capability"));
  ASSERT_TRUE(is_platform_builtin_with_argument("has_capability"));
  ASSERT_FALSE(is_platform_builtin_with_argument("target_os"));
}
