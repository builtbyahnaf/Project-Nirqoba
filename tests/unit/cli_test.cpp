#include "test_harness.h"

#include "nirqoba/CLI/CommandLine.h"
#include "nirqoba/CLI/Driver.h"
#include "nirqoba/Driver/ProcessRunner.h"

#include <cstdio>
#include <filesystem>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

using namespace nirq;
using namespace std;

TEST(CliTest, ParseVersionAndHelp) {
  {
    const char* argv[] = {"nirqoba", "version"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(2, argv, opts, err));
    ASSERT_EQ(opts.command, CommandKind::Version);
  }
  {
    const char* argv[] = {"nirqoba", "--help"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(2, argv, opts, err));
    ASSERT_EQ(opts.command, CommandKind::Help);
  }
  {
    const char* argv[] = {"nirqoba", "help", "build"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(3, argv, opts, err));
    ASSERT_EQ(opts.command, CommandKind::Help);
    ASSERT_EQ(opts.help_topic, "build");
  }
}

#if defined(_WIN32)
static std::wstring widen_probe_path(const std::string& text) {
  if (text.empty()) return std::wstring();
  const int needed = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                         static_cast<int>(text.size()), nullptr,
                                         0);
  if (needed <= 0) return std::wstring();
  std::wstring out(static_cast<size_t>(needed), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                      out.data(), needed);
  return out;
}

static std::string handle_probe_path() {
  wchar_t buffer[4096];
  const DWORD len =
      GetModuleFileNameW(nullptr, buffer, sizeof(buffer) / sizeof(buffer[0]));
  if (len == 0 || len >= sizeof(buffer) / sizeof(buffer[0])) return {};
  const std::filesystem::path exe(buffer, buffer + len);
  return (exe.parent_path() / "nirqoba_handle_probe.exe").string();
}
#endif

TEST(CliTest, ProcessRunnerRestrictsInheritedHandles) {
#if defined(_WIN32)
  const std::string probe = handle_probe_path();
  ASSERT_FALSE(probe.empty());
  const char marker[] = "nirqoba-s12-inherited-marker";
  SECURITY_ATTRIBUTES sa{};
  sa.nLength = sizeof(sa);
  sa.bInheritHandle = TRUE;
  HANDLE read_end = INVALID_HANDLE_VALUE;
  HANDLE write_end = INVALID_HANDLE_VALUE;
  ASSERT_NE(CreatePipe(&read_end, &write_end, &sa, 0), 0);
  DWORD written = 0;
  ASSERT_NE(WriteFile(write_end, marker, sizeof(marker) - 1, &written, nullptr),
            0);
  ASSERT_EQ(written, static_cast<DWORD>(sizeof(marker) - 1));
  CloseHandle(write_end);
  const std::string handle_arg = std::to_string(
      static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(read_end)));

  // Positive control: a direct inheriting CreateProcessW lets the probe read
  // the marker from the inherited pipe, proving the probe detects inheritance.
  {
    std::wstring cmdline = L"\"" + widen_probe_path(probe) + L"\" " +
                           widen_probe_path(handle_arg);
    std::vector<wchar_t> buf(cmdline.begin(), cmdline.end());
    buf.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    ASSERT_NE(CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE, 0,
                             nullptr, nullptr, &si, &pi),
              0);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 99;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    ASSERT_EQ(code, DWORD{0});
  }

  const ProcessResult restricted = run_process(probe, {handle_arg});
  ASSERT_TRUE(restricted.launched);
  ASSERT_EQ(restricted.exit_code, 1);
  CloseHandle(read_end);
#endif
}

TEST(CliTest, ParseNvePolicyFlag) {
  {
    const char* argv[] = {"nirqoba", "check", "main.nrqba"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(3, argv, opts, err));
    ASSERT_TRUE(opts.nve_policy.mode == nve::NvePolicyMode::Advisory);
    ASSERT_TRUE(opts.nve_policy.source == nve::NvePolicySource::Default);
  }
  {
    const char* argv[] = {"nirqoba", "check", "main.nrqba", "--nve-policy=enforce"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(opts.nve_policy.mode == nve::NvePolicyMode::Enforce);
    ASSERT_TRUE(opts.nve_policy.source == nve::NvePolicySource::CommandLine);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--nve-policy", "advisory"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(5, argv, opts, err));
    ASSERT_TRUE(opts.nve_policy.mode == nve::NvePolicyMode::Advisory);
    ASSERT_TRUE(opts.nve_policy.source == nve::NvePolicySource::CommandLine);
  }
  {
    // --no-warnings is an output filter only; it never changes the policy mode.
    const char* argv[] = {"nirqoba", "check", "main.nrqba", "--no-warnings",
                          "--nve-policy=enforce"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(5, argv, opts, err));
    ASSERT_TRUE(!opts.warning_filter.enabled);
    ASSERT_TRUE(opts.nve_policy.mode == nve::NvePolicyMode::Enforce);
    ASSERT_TRUE(opts.nve_policy.source == nve::NvePolicySource::CommandLine);
  }
  {
    const char* argv[] = {"nirqoba", "check", "main.nrqba", "--nve-policy=bogus"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(!parse_command_line(4, argv, opts, err));
    ASSERT_EQ(err, std::string("invalid NVE policy 'bogus'; expected advisory or enforce"));
    ASSERT_TRUE(opts.nve_policy.mode == nve::NvePolicyMode::Advisory);
    ASSERT_TRUE(opts.nve_policy.source == nve::NvePolicySource::Default);
  }
  {
    const char* argv[] = {"nirqoba", "check", "main.nrqba", "--nve-policy"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(!parse_command_line(4, argv, opts, err));
    ASSERT_EQ(err, std::string("missing mode after '--nve-policy'"));
  }
}

TEST(CliTest, ParseBuildCommand) {
  const char* argv[] = {"nirqoba", "build", "main.nrqba", "-o", "bin/main.exe", "--emit=obj"};
  CommandLineOptions opts;
  std::string err;
  ASSERT_TRUE(parse_command_line(6, argv, opts, err));
  ASSERT_EQ(opts.command, CommandKind::Build);
  ASSERT_EQ(opts.source_paths.size(), 1u);
  ASSERT_EQ(opts.source_paths[0], "main.nrqba");
  ASSERT_EQ(opts.output_path, "bin/main.exe");
  ASSERT_EQ(opts.emit, EmitKind::Obj);
}

TEST(CliTest, ParseRunCommandWithTrailingArgs) {
  const char* argv[] = {"nirqoba", "run", "prog.nrqba", "--", "arg1", "arg2"};
  CommandLineOptions opts;
  std::string err;
  ASSERT_TRUE(parse_command_line(6, argv, opts, err));
  ASSERT_EQ(opts.command, CommandKind::Run);
  ASSERT_EQ(opts.source_paths.size(), 1u);
  ASSERT_EQ(opts.source_paths[0], "prog.nrqba");
  ASSERT_EQ(opts.trailing_args.size(), 2u);
  ASSERT_EQ(opts.trailing_args[0], "arg1");
  ASSERT_EQ(opts.trailing_args[1], "arg2");
}

TEST(CliTest, RunKeepsArtifactsOnlyWhenRequested) {
  {
    const char* argv[] = {"nirqoba", "run", "prog.nrqba"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(3, argv, opts, err));
    ASSERT_FALSE(opts.keep_artifacts);
  }
  {
    const char* argv[] = {"nirqoba", "run", "prog.nrqba", "--keep-artifacts"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(opts.keep_artifacts);
  }
}

TEST(CliTest, CheckRejectsInvalidEmitKind) {
  const char* argv[] = {"nirqoba", "check", "main.nrqba", "--emit=mlir"};
  CommandLineOptions opts;
  std::string err;
  ASSERT_FALSE(parse_command_line(4, argv, opts, err));
}

TEST(CliTest, RejectsUnknownOption) {
  const char* argv[] = {"nirqoba", "build", "main.nrqba", "--unknown-flag"};
  CommandLineOptions opts;
  std::string err;
  ASSERT_FALSE(parse_command_line(4, argv, opts, err));
}

TEST(CliTest, ParsesOptimizationLevels) {
  const char* levels[] = {"-O0", "-O1", "-O2", "-O3", "-Os", "-Oz"};
  const OptimizationLevel expected[] = {
      OptimizationLevel::O0, OptimizationLevel::O1, OptimizationLevel::O2,
      OptimizationLevel::O3, OptimizationLevel::Os, OptimizationLevel::Oz};
  for (size_t index = 0; index < 6; ++index) {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", levels[index]};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_EQ(opts.optimization_level, expected[index]);
  }

  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--opt-level=z"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_EQ(opts.optimization_level, OptimizationLevel::Oz);
  }

  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "-O9"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(err.find("invalid optimization level") != string::npos);
  }
}

TEST(CliTest, ParsesTargetSelection) {
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--native"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_EQ(opts.target_profile, TargetProfile::Native);
    ASSERT_TRUE(opts.target_profile_specified);
    ASSERT_TRUE(opts.native_profile_requested);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--target-cpu=znver4"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_EQ(opts.target_cpu, "znver4");
    ASSERT_EQ(opts.target_profile, TargetProfile::Explicit);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(3, argv, opts, err));
    ASSERT_EQ(opts.target_profile, TargetProfile::Portable);
    ASSERT_FALSE(opts.target_profile_specified);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--target-profile=portable"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_EQ(opts.target_profile, TargetProfile::Portable);
    ASSERT_TRUE(opts.target_profile_specified);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--target",
                          "x86_64-unknown-linux-gnu"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(5, argv, opts, err));
    ASSERT_EQ(opts.target_triple, "x86_64-unknown-linux-gnu");
    ASSERT_EQ(opts.target_profile, TargetProfile::Explicit);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--target-cpu=native"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_EQ(opts.target_profile, TargetProfile::Native);
    ASSERT_TRUE(opts.native_profile_requested);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--target-profile=fastest"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(err.find("invalid target profile") != string::npos);
  }
}

TEST(CliTest, ParsesLlvmEmitVariants) {
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--emit=llvm"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_EQ(opts.emit, EmitKind::Llvm);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--emit=llvm-raw"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_EQ(opts.emit, EmitKind::LlvmRaw);
  }
}

TEST(CliTest, ParsesRemarkModes) {
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--remarks"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(opts.emit_remarks);
    ASSERT_FALSE(opts.remarks_missed_only);
    ASSERT_TRUE(opts.remark_filter.empty());
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--remarks=missed"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(opts.emit_remarks);
    ASSERT_TRUE(opts.remarks_missed_only);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--remarks=loop-vectorize"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(opts.emit_remarks);
    ASSERT_FALSE(opts.remarks_missed_only);
    ASSERT_EQ(opts.remark_filter, "loop-vectorize");
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--remarks="};
    CommandLineOptions opts;
    std::string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
  }
}

TEST(CliTest, ParsesLayoutEmitKind) {
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--emit=layout"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(opts.emit_specified);
    ASSERT_EQ(opts.emit, EmitKind::Layout);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--emit=layouts"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
  }
}

TEST(CliTest, ParsesIpoPolicy) {
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(3, argv, opts, err));
    ASSERT_EQ(opts.ipo_mode, IpoMode::Standard);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--ipo=aggressive"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_EQ(opts.ipo_mode, IpoMode::Aggressive);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--ipo", "minimal"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(5, argv, opts, err));
    ASSERT_EQ(opts.ipo_mode, IpoMode::Minimal);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--ipo=full"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(err.find("invalid interprocedural mode") != string::npos);
  }
}

TEST(CliTest, ParsesPgoPolicy) {
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(3, argv, opts, err));
    ASSERT_EQ(opts.pgo_mode, PgoMode::None);
    ASSERT_EQ(opts.pgo_cold_mode, PgoColdMode::Default);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--pgo-generate"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_EQ(opts.pgo_mode, PgoMode::Generate);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--pgo-use=build/app.profdata", "--pgo-cold=minsize"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(5, argv, opts, err));
    ASSERT_EQ(opts.pgo_mode, PgoMode::Use);
    ASSERT_EQ(opts.pgo_profile_path, "build/app.profdata");
    ASSERT_EQ(opts.pgo_cold_mode, PgoColdMode::MinSize);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--pgo-sample", "app.sample"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(5, argv, opts, err));
    ASSERT_EQ(opts.pgo_mode, PgoMode::Sample);
    ASSERT_EQ(opts.pgo_profile_path, "app.sample");
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--pgo-generate", "--pgo-use=app.profdata"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_FALSE(parse_command_line(5, argv, opts, err));
    ASSERT_TRUE(err.find("conflicting") != string::npos);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--pgo-cold=hot"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(err.find("invalid cold-function mode") != string::npos);
  }
}

TEST(CliTest, ParsesFastMath) {
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--fast-math"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(opts.fast_math);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(3, argv, opts, err));
    ASSERT_FALSE(opts.fast_math);
  }
}

TEST(CliTest, ParseRunForwardsPostScriptArgsWithoutDashDash) {
  const char* argv[] = {"nirqoba", "run", "prog.nrqba", "alpha", "beta", "--flag"};
  CommandLineOptions opts;
  std::string err;
  ASSERT_TRUE(parse_command_line(6, argv, opts, err));
  ASSERT_EQ(opts.command, CommandKind::Run);
  ASSERT_EQ(opts.source_paths.size(), 1u);
  ASSERT_EQ(opts.source_paths[0], "prog.nrqba");
  ASSERT_EQ(opts.trailing_args.size(), 3u);
  ASSERT_EQ(opts.trailing_args[0], "alpha");
  ASSERT_EQ(opts.trailing_args[1], "beta");
  ASSERT_EQ(opts.trailing_args[2], "--flag");
}

TEST(CliTest, ParseTestForwardsArgsAfterDashDash) {
  const char* argv[] = {"nirqoba", "test", "--", "filter", "--verbose"};
  CommandLineOptions opts;
  std::string err;
  ASSERT_TRUE(parse_command_line(5, argv, opts, err));
  ASSERT_EQ(opts.command, CommandKind::Test);
  ASSERT_TRUE(opts.source_paths.empty());
  ASSERT_EQ(opts.trailing_args.size(), 2u);
  ASSERT_EQ(opts.trailing_args[0], "filter");
  ASSERT_EQ(opts.trailing_args[1], "--verbose");
}

TEST(CliTest, ParsesDebugInfoFlagSeparatelyFromDebugRuntime) {
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--debug"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(opts.emit_debug_info);
    ASSERT_FALSE(opts.debug_enabled);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(3, argv, opts, err));
    ASSERT_FALSE(opts.emit_debug_info);
    ASSERT_FALSE(opts.debug_enabled);
  }
}

TEST(CliTest, ParsesLinkLibAndLinkArgFlags) {
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--link-lib", "user32",
                          "--link-lib=gdi32.lib",
                          "--link-search-path", "libs",
                          "--link-search-path=native/lib",
                          "--link-arg", "/STACK:4194304",
                          "--link-arg=/OPT:REF"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_TRUE(parse_command_line(12, argv, opts, err));
    ASSERT_EQ(opts.link_libs.size(), 2u);
    ASSERT_EQ(opts.link_libs[0], "user32");
    ASSERT_EQ(opts.link_libs[1], "gdi32.lib");
    ASSERT_EQ(opts.link_search_paths.size(), 2u);
    ASSERT_EQ(opts.link_search_paths[0], "libs");
    ASSERT_EQ(opts.link_search_paths[1], "native/lib");
    ASSERT_EQ(opts.link_args.size(), 2u);
    ASSERT_EQ(opts.link_args[0], "/STACK:4194304");
    ASSERT_EQ(opts.link_args[1], "/OPT:REF");
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--link-search-path"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--link-search-path="};
    CommandLineOptions opts;
    std::string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--link-lib"};
    CommandLineOptions opts;
    std::string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--link-arg="};
    CommandLineOptions opts;
    std::string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
  }
}

TEST(CliTest, ParsesWarningSelectionFlags) {
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(3, argv, opts, err));
    ASSERT_TRUE(opts.warning_filter.enabled);
    ASSERT_EQ(opts.warning_filter.minimum_level, WarningLevel::Low);
    ASSERT_FALSE(opts.warning_filter.selection_only);
    ASSERT_EQ(opts.warning_confirmation, WarningConfirmation::Auto);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--warnings=high"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(opts.warning_filter.enabled);
    ASSERT_EQ(opts.warning_filter.minimum_level, WarningLevel::High);
    ASSERT_FALSE(opts.warning_filter.selection_only);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--warnings=NRQ4001,NRQ4002"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(opts.warning_filter.selection_only);
    ASSERT_TRUE(opts.warning_filter.allows(diag::kRedundantModuleQualification));
    ASSERT_TRUE(opts.warning_filter.allows(diag::kRedundantModuleAlias));
    ASSERT_FALSE(opts.warning_filter.allows(diag::kDuplicateSelectiveImport));
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--warnings=high,+NRQ4003,-NRQ4001"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_EQ(opts.warning_filter.minimum_level, WarningLevel::High);
    ASSERT_FALSE(opts.warning_filter.selection_only);
    ASSERT_TRUE(opts.warning_filter.allows(diag::kDuplicateSelectiveImport));
    ASSERT_FALSE(opts.warning_filter.allows(diag::kRedundantModuleQualification));
    ASSERT_FALSE(opts.warning_filter.allows(diag::kRedundantModuleAlias));
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--warnings=-NRQ4001"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_FALSE(opts.warning_filter.selection_only);
    ASSERT_FALSE(opts.warning_filter.allows(diag::kRedundantModuleQualification));
    ASSERT_TRUE(opts.warning_filter.allows(diag::kRedundantModuleAlias));
    ASSERT_TRUE(opts.warning_filter.allows(diag::kDuplicateSelectiveImport));
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--warnings=none,+NRQ4002"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_FALSE(opts.warning_filter.enabled);
    ASSERT_FALSE(opts.warning_filter.selection_only);
    ASSERT_TRUE(opts.warning_filter.allows(diag::kRedundantModuleAlias));
    ASSERT_FALSE(opts.warning_filter.allows(diag::kRedundantModuleQualification));
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--warnings",
                          "low"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(5, argv, opts, err));
    ASSERT_EQ(opts.warning_filter.minimum_level, WarningLevel::Low);
  }
}

TEST(CliTest, ParsesWarningLevelAndConfirmationFlags) {
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--warning-level=medium"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_EQ(opts.warning_filter.minimum_level, WarningLevel::Medium);
    ASSERT_TRUE(opts.warning_filter.enabled);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--warning-level", "high"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(5, argv, opts, err));
    ASSERT_EQ(opts.warning_filter.minimum_level, WarningLevel::High);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--no-warnings"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_FALSE(opts.warning_filter.enabled);
    ASSERT_FALSE(opts.warning_filter.allows(diag::kRedundantModuleQualification));
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--warning-confirm=always"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_EQ(opts.warning_confirmation, WarningConfirmation::Always);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--warning-confirm", "never"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(5, argv, opts, err));
    ASSERT_EQ(opts.warning_confirmation, WarningConfirmation::Never);
  }
}

TEST(CliTest, RejectsInvalidWarningOptions) {
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--warnings=NRQ9999"};
    CommandLineOptions opts;
    string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(err.find("unknown warning code") != string::npos);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--warning-level=extreme"};
    CommandLineOptions opts;
    string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(err.find("invalid warning level") != string::npos);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--warning-confirm=maybe"};
    CommandLineOptions opts;
    string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(err.find("invalid warning confirmation") != string::npos);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--warnings=high,"};
    CommandLineOptions opts;
    string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--warnings"};
    CommandLineOptions opts;
    string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
  }
}

TEST(CliTest, ParseCapabilityOverrides) {
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--capability=-terminal"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_EQ(opts.capability_overrides.size(), 1u);
    ASSERT_EQ(opts.capability_overrides[0], string("-terminal"));
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--capability", "+ffi",
                          "--capability", "+", "network"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(8, argv, opts, err));
    ASSERT_EQ(opts.capability_overrides.size(), 2u);
    ASSERT_EQ(opts.capability_overrides[0], string("+ffi"));
    ASSERT_EQ(opts.capability_overrides[1], string("+network"));
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--capability"};
    CommandLineOptions opts;
    string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(err.find("missing capability override") != string::npos);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--capability=terminal"};
    CommandLineOptions opts;
    string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(err.find("malformed capability override") != string::npos);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--capability="};
    CommandLineOptions opts;
    string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(err.find("empty capability override") != string::npos);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--capability=+gpu"};
    CommandLineOptions opts;
    string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(err.find("unknown capability 'gpu'") != string::npos);
  }
}

TEST(CliTest, ParseTargetCommand) {
  {
    const char* argv[] = {"nirqoba", "target"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(2, argv, opts, err));
    ASSERT_EQ(opts.command, CommandKind::Target);
    ASSERT_TRUE(opts.source_paths.empty());
    ASSERT_EQ(opts.target_profile, TargetProfile::Portable);
  }
  {
    const char* argv[] = {"nirqoba", "target",
                          "--target", "x86_64-unknown-linux-gnu",
                          "--capability=-terminal"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(5, argv, opts, err));
    ASSERT_EQ(opts.command, CommandKind::Target);
    ASSERT_EQ(opts.target_triple, string("x86_64-unknown-linux-gnu"));
    ASSERT_EQ(opts.target_profile, TargetProfile::Explicit);
    ASSERT_EQ(opts.capability_overrides.size(), 1u);
    ASSERT_EQ(opts.capability_overrides[0], string("-terminal"));
  }
  {
    const char* argv[] = {"nirqoba", "target", "main.nrqba"};
    CommandLineOptions opts;
    string err;
    ASSERT_FALSE(parse_command_line(3, argv, opts, err));
    ASSERT_TRUE(err.find("takes no source file") != string::npos);
  }
  {
    const char* argv[] = {"nirqoba", "help", "target"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(3, argv, opts, err));
    ASSERT_EQ(opts.command, CommandKind::Help);
    ASSERT_EQ(opts.help_topic, string("target"));
  }
  {
    const char* argv[] = {"nirqoba", "target", "--help"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(3, argv, opts, err));
    ASSERT_EQ(opts.command, CommandKind::Help);
    ASSERT_EQ(opts.help_topic, string("target"));
  }
}

TEST(CliTest, ParseDepInfoAndMessageFormat) {
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--dep-info", "out.d", "--message-format=json"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(6, argv, opts, err));
    ASSERT_EQ(opts.dep_info_path, string("out.d"));
    ASSERT_TRUE(opts.json_diagnostics);
  }
  {
    const char* argv[] = {"nirqoba", "check", "main.nrqba",
                          "--dep-info=build/deps.txt",
                          "--message-format", "json"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(6, argv, opts, err));
    ASSERT_EQ(opts.dep_info_path, string("build/deps.txt"));
    ASSERT_TRUE(opts.json_diagnostics);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--message-format=json", "--message-format=human"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(6, argv, opts, err));
    ASSERT_FALSE(opts.json_diagnostics);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--message-format=xml"};
    CommandLineOptions opts;
    string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(err.find("invalid message format") != string::npos);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--dep-info"};
    CommandLineOptions opts;
    string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(err.find("missing path") != string::npos);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--dep-info="};
    CommandLineOptions opts;
    string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(err.find("empty path") != string::npos);
  }
}

TEST(CliTest, ParsesIgnoreWarningsFlag) {
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(3, argv, opts, err));
    ASSERT_FALSE(opts.ignore_warnings);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--ignore-warnings"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(opts.ignore_warnings);
    // Presentation-only: warning recording stays enabled by default.
    ASSERT_TRUE(opts.warning_filter.enabled);
    ASSERT_EQ(opts.warning_filter.minimum_level, WarningLevel::Low);
  }
  {
    // The flag consumes no argument: the following positional is a source.
    const char* argv[] = {"nirqoba", "build", "--ignore-warnings",
                          "main.nrqba"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(opts.ignore_warnings);
    ASSERT_EQ(opts.source_paths.size(), 1u);
    ASSERT_EQ(opts.source_paths[0], string("main.nrqba"));
  }
  {
    // Repeating the flag is deterministic and idempotent.
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--ignore-warnings", "--ignore-warnings"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(5, argv, opts, err));
    ASSERT_TRUE(opts.ignore_warnings);
    ASSERT_TRUE(opts.warning_filter.enabled);
  }
  {
    // Accepted by every compiler command that shares warning options.
    const char* check_argv[] = {"nirqoba", "check", "main.nrqba",
                                "--ignore-warnings"};
    CommandLineOptions check_opts;
    string check_err;
    ASSERT_TRUE(parse_command_line(4, check_argv, check_opts, check_err));
    ASSERT_TRUE(check_opts.ignore_warnings);

    const char* run_argv[] = {"nirqoba", "run", "main.nrqba",
                              "--ignore-warnings", "--", "alpha",
                              "--beta"};
    CommandLineOptions run_opts;
    string run_err;
    ASSERT_TRUE(parse_command_line(7, run_argv, run_opts, run_err));
    ASSERT_TRUE(run_opts.ignore_warnings);
    ASSERT_EQ(run_opts.trailing_args.size(), 2u);
    ASSERT_EQ(run_opts.trailing_args[0], string("alpha"));
    ASSERT_EQ(run_opts.trailing_args[1], string("--beta"));

    const char* test_argv[] = {"nirqoba", "test", "--ignore-warnings"};
    CommandLineOptions test_opts;
    string test_err;
    ASSERT_TRUE(parse_command_line(3, test_argv, test_opts, test_err));
    ASSERT_TRUE(test_opts.ignore_warnings);
    ASSERT_EQ(test_opts.command, CommandKind::Test);
  }
}

TEST(CliTest, RejectsMalformedIgnoreWarningsValue) {
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--ignore-warnings=1"};
    CommandLineOptions opts;
    string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
    ASSERT_EQ(err, string("unknown option '--ignore-warnings=1'"));
    ASSERT_FALSE(opts.ignore_warnings);
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--ignore-warnings="};
    CommandLineOptions opts;
    string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
    ASSERT_EQ(err, string("unknown option '--ignore-warnings='"));
  }
}

TEST(CliTest, IgnoreWarningsComposesWithExistingFlags) {
  {
    // --no-warnings still disables recording; --ignore-warnings is independent.
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--no-warnings", "--ignore-warnings"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(5, argv, opts, err));
    ASSERT_FALSE(opts.warning_filter.enabled);
    ASSERT_TRUE(opts.ignore_warnings);
  }
  {
    // Warning selection filters generation; presentation suppression is separate.
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--warnings=NRQ4105", "--ignore-warnings"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(5, argv, opts, err));
    ASSERT_TRUE(opts.warning_filter.selection_only);
    ASSERT_TRUE(opts.warning_filter.allows("NRQ4105"));
    ASSERT_FALSE(opts.warning_filter.allows("NRQ4101"));
    ASSERT_TRUE(opts.ignore_warnings);
  }
  {
    // JSON output keeps records; the option does not alter policy mode.
    const char* argv[] = {"nirqoba", "check", "main.nrqba",
                          "--ignore-warnings", "--message-format=json",
                          "--nve-policy=enforce"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(6, argv, opts, err));
    ASSERT_TRUE(opts.ignore_warnings);
    ASSERT_TRUE(opts.json_diagnostics);
    ASSERT_TRUE(opts.nve_policy.mode == nve::NvePolicyMode::Enforce);
    ASSERT_TRUE(opts.nve_policy.source == nve::NvePolicySource::CommandLine);
  }
}

TEST(CliTest, IgnoreWarningsDoesNotPersistBetweenInvocations) {
  {
    const char* with_flag[] = {"nirqoba", "build", "main.nrqba",
                               "--ignore-warnings"};
    CommandLineOptions first;
    string err;
    ASSERT_TRUE(parse_command_line(4, with_flag, first, err));
    ASSERT_TRUE(first.ignore_warnings);

    // A fresh invocation gets a fresh option state: nothing is persisted.
    const char* without_flag[] = {"nirqoba", "build", "main.nrqba"};
    CommandLineOptions second;
    ASSERT_TRUE(parse_command_line(3, without_flag, second, err));
    ASSERT_FALSE(second.ignore_warnings);
    ASSERT_TRUE(second.warning_filter.enabled);
    ASSERT_EQ(second.warning_filter.minimum_level, WarningLevel::Low);
  }
}

TEST(CliTest, ParseCfgSymbols) {
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--cfg-symbol=use_alt",
                          "--cfg-symbol", "use_simd"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(6, argv, opts, err));
    ASSERT_EQ(opts.cfg_symbols.size(), 2u);
    ASSERT_EQ(opts.cfg_symbols[0], string("use_alt"));
    ASSERT_EQ(opts.cfg_symbols[1], string("use_simd"));
  }
  {
    const char* argv[] = {"nirqoba", "target", "--cfg-symbol=use_alt"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(3, argv, opts, err));
    ASSERT_EQ(opts.command, CommandKind::Target);
    ASSERT_EQ(opts.cfg_symbols.size(), 1u);
    ASSERT_EQ(opts.cfg_symbols[0], string("use_alt"));
  }
  {
    const char* argv[] = {"nirqoba", "check", "main.nrqba", "--cfg-symbol"};
    CommandLineOptions opts;
    string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(err.find("missing configuration symbol") != string::npos);
  }
  {
    const char* argv[] = {"nirqoba", "check", "main.nrqba", "--cfg-symbol=1bad"};
    CommandLineOptions opts;
    string err;
    ASSERT_FALSE(parse_command_line(4, argv, opts, err));
    ASSERT_TRUE(err.find("invalid configuration symbol") != string::npos);
  }
}

TEST(CliTest, ParsesSupplyChainCommandsAndOptions) {
  {
    const char* argv[] = {"nirqoba", "lock"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(2, argv, opts, err));
    ASSERT_EQ(opts.command, CommandKind::Lock);
    ASSERT_TRUE(opts.lockfile_path.empty());
  }
  {
    const char* argv[] = {"nirqoba", "lock", "--lockfile", "custom.lock"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(4, argv, opts, err));
    ASSERT_EQ(opts.command, CommandKind::Lock);
    ASSERT_EQ(opts.lockfile_path, string("custom.lock"));
  }
  {
    const char* argv[] = {"nirqoba", "sign", "prov.txt", "-o", "sig.txt",
                          "--key-file=key.bin"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(6, argv, opts, err));
    ASSERT_EQ(opts.command, CommandKind::Sign);
    ASSERT_EQ(opts.source_paths.size(), 1u);
    ASSERT_EQ(opts.source_paths[0], string("prov.txt"));
    ASSERT_EQ(opts.output_path, string("sig.txt"));
    ASSERT_EQ(opts.key_file_path, string("key.bin"));
  }
  {
    const char* argv[] = {
        "nirqoba", "verify", "app.exe", "--provenance", "prov.txt",
        "--attestation=att.txt", "--signature", "sig.txt", "--trust-store",
        "trust.txt", "--key-file", "key.bin", "--policy=policy.txt",
        "--lockfile", "Nirqoba.lock", "--require-lockfile",
        "--rollback-state", "rollback.txt", "--product", "nirqoba",
        "--version=1.262-beta"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(21, argv, opts, err));
    ASSERT_EQ(opts.command, CommandKind::Verify);
    ASSERT_EQ(opts.source_paths.size(), 1u);
    ASSERT_EQ(opts.source_paths[0], string("app.exe"));
    ASSERT_EQ(opts.provenance_path, string("prov.txt"));
    ASSERT_EQ(opts.attestation_path, string("att.txt"));
    ASSERT_EQ(opts.signature_path, string("sig.txt"));
    ASSERT_EQ(opts.trust_store_path, string("trust.txt"));
    ASSERT_EQ(opts.key_file_path, string("key.bin"));
    ASSERT_EQ(opts.policy_path, string("policy.txt"));
    ASSERT_EQ(opts.lockfile_path, string("Nirqoba.lock"));
    ASSERT_TRUE(opts.require_lockfile);
    ASSERT_EQ(opts.rollback_state_path, string("rollback.txt"));
    ASSERT_EQ(opts.rollback_product, string("nirqoba"));
    ASSERT_EQ(opts.rollback_version, string("1.262-beta"));
  }
  {
    const char* argv[] = {
        "nirqoba", "build", "--provenance=prov.txt", "--attestation=att.txt",
        "--signature=sig.txt", "--key-file=key.bin", "--policy=policy.txt",
        "--require-lockfile", "--rollback-state=rb.txt", "-o", "app.exe"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(11, argv, opts, err));
    ASSERT_EQ(opts.command, CommandKind::Build);
    ASSERT_EQ(opts.provenance_path, string("prov.txt"));
    ASSERT_EQ(opts.attestation_path, string("att.txt"));
    ASSERT_EQ(opts.signature_path, string("sig.txt"));
    ASSERT_EQ(opts.key_file_path, string("key.bin"));
    ASSERT_EQ(opts.policy_path, string("policy.txt"));
    ASSERT_TRUE(opts.require_lockfile);
    ASSERT_EQ(opts.rollback_state_path, string("rb.txt"));
    ASSERT_EQ(opts.output_path, string("app.exe"));
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--provenance", "prov.txt", "--emit=obj"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(6, argv, opts, err));
    ASSERT_EQ(opts.emit, EmitKind::Obj);
    ASSERT_EQ(opts.provenance_path, string("prov.txt"));
  }
  {
    const char* argv[] = {"nirqoba", "lock", "--help"};
    CommandLineOptions opts;
    string err;
    ASSERT_TRUE(parse_command_line(3, argv, opts, err));
    ASSERT_EQ(opts.command, CommandKind::Help);
    ASSERT_EQ(opts.help_topic, string("lock"));
  }
}

TEST(CliTest, RejectsInvalidSupplyChainOptionUse) {
  const auto rejects = [](int argc, const char* const* argv,
                          const char* fragment) {
    CommandLineOptions opts;
    string err;
    if (parse_command_line(argc, argv, opts, err)) return false;
    return err.find(fragment) != string::npos;
  };
  {
    const char* argv[] = {"nirqoba", "run", "prog.nrqba", "--provenance",
                          "prov.txt"};
    ASSERT_TRUE(rejects(5, argv,
        "supply-chain evidence options are only supported with 'build', "
        "'lock', 'sign' or 'verify'"));
  }
  {
    const char* argv[] = {"nirqoba", "check", "main.nrqba", "--policy",
                          "policy.txt"};
    ASSERT_TRUE(rejects(5, argv,
        "supply-chain evidence options are only supported"));
  }
  {
    const char* argv[] = {"nirqoba", "test", "--require-lockfile"};
    ASSERT_TRUE(rejects(3, argv,
        "supply-chain evidence options are only supported"));
  }
  {
    const char* argv[] = {"nirqoba", "target", "--version", "1.262-beta"};
    ASSERT_TRUE(rejects(4, argv,
        "supply-chain evidence options are only supported"));
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--attestation",
                          "att.txt"};
    ASSERT_TRUE(rejects(5, argv, "'--attestation' requires '--provenance'"));
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--signature",
                          "sig.txt"};
    ASSERT_TRUE(rejects(5, argv, "'--signature' requires '--provenance'"));
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--provenance",
                          "prov.txt", "--signature", "sig.txt"};
    ASSERT_TRUE(rejects(7, argv, "'--signature' requires '--key-file'"));
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--provenance",
                          "prov.txt", "--emit=mlir"};
    ASSERT_TRUE(rejects(6, argv,
        "supply-chain evidence requires a built artifact (exe or obj)"));
  }
  {
    const char* argv[] = {"nirqoba", "lock", "Nirqoba.toml"};
    ASSERT_TRUE(rejects(3, argv,
        "'lock' works on the current project and takes no file"));
  }
  {
    const char* argv[] = {"nirqoba", "lock", "--", "extra"};
    ASSERT_TRUE(rejects(4, argv, "'lock' does not accept arguments after '--'"));
  }
  {
    const char* argv[] = {"nirqoba", "sign"};
    ASSERT_TRUE(rejects(2, argv, "'sign' takes exactly one payload file"));
  }
  {
    const char* argv[] = {"nirqoba", "sign", "a.txt", "b.txt", "-o", "s.txt",
                          "--key-file", "key.bin"};
    ASSERT_TRUE(rejects(8, argv, "'sign' takes exactly one payload file"));
  }
  {
    const char* argv[] = {"nirqoba", "sign", "prov.txt", "--key-file",
                          "key.bin"};
    ASSERT_TRUE(rejects(5, argv, "'sign' requires '-o <signature-path>'"));
  }
  {
    const char* argv[] = {"nirqoba", "sign", "prov.txt", "-o", "sig.txt"};
    ASSERT_TRUE(rejects(5, argv, "'sign' requires '--key-file <path>'"));
  }
  {
    const char* argv[] = {"nirqoba", "verify"};
    ASSERT_TRUE(rejects(2, argv, "'verify' takes exactly one artifact file"));
  }
  {
    const char* argv[] = {"nirqoba", "verify", "a.exe", "b.exe"};
    ASSERT_TRUE(rejects(4, argv, "'verify' takes exactly one artifact file"));
  }
  {
    const char* argv[] = {"nirqoba", "verify", "a.exe", "--", "extra"};
    ASSERT_TRUE(rejects(5, argv,
        "'verify' does not accept arguments after '--'"));
  }
  {
    const char* argv[] = {"nirqoba", "verify", "a.exe", "--provenance",
                          "prov.txt", "--signature", "sig.txt"};
    ASSERT_TRUE(rejects(7, argv,
        "'--signature' verification requires '--trust-store'"));
  }
  {
    const char* argv[] = {"nirqoba", "verify", "a.exe", "--attestation",
                          "att.txt"};
    ASSERT_TRUE(rejects(5, argv, "'--attestation' requires '--provenance'"));
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba",
                          "--rollback-state", "rb.txt"};
    ASSERT_TRUE(rejects(5, argv, "'--rollback-state' requires '--key-file'"));
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--policy"};
    ASSERT_TRUE(rejects(4, argv, "missing value after '--policy'"));
  }
  {
    const char* argv[] = {"nirqoba", "build", "main.nrqba", "--policy="};
    ASSERT_TRUE(rejects(4, argv, "empty value for '--policy'"));
  }
}
